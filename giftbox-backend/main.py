import os, random, time, unicodedata
from datetime import date, datetime, timedelta
from zoneinfo import ZoneInfo
import psycopg
from fastapi import FastAPI, Header, HTTPException, Depends, Body
from fastapi.responses import PlainTextResponse

KEY = os.environ["KEY"]
DB = os.environ["DATABASE_URL"]

def q(sql, args=()):
    with psycopg.connect(DB) as con:
        cur = con.execute(sql, args)
        return cur.fetchall() if cur.description else []

q("CREATE TABLE IF NOT EXISTS msg(id SERIAL PRIMARY KEY, cat TEXT, body TEXT, shown DOUBLE PRECISION DEFAULT 0)")

q("CREATE TABLE IF NOT EXISTS special(md TEXT PRIMARY KEY)")
q("ALTER TABLE special ADD COLUMN IF NOT EXISTS body TEXT")
q("CREATE TABLE IF NOT EXISTS start(id INTEGER PRIMARY KEY, day TEXT)")

def today():
    return datetime.now(ZoneInfo(os.getenv("TZ_NAME", "UTC"))).date()

def todays_note():
    r = q("SELECT body FROM special WHERE md=%s AND body IS NOT NULL", (today().strftime("%m-%d"),))
    return r[0][0] if r else None

def auth(x_key: str = Header()):
    if x_key != KEY:
        raise HTTPException(401)

app = FastAPI(dependencies=[Depends(auth)])

def clean(s):  # the OLED font is ASCII only
    s = s.translate(str.maketrans({"’": "'", "‘": "'", "“": '"', "”": '"', "—": "-", "–": "-", "…": "..."}))
    return unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode().strip()

@app.get("/categories", response_class=PlainTextResponse)
def categories():
    cats = [r[0] for r in q("SELECT DISTINCT cat FROM msg WHERE cat<>'secret' ORDER BY cat")]
    if todays_note():
        cats.insert(0, "secret")
    return "\n".join(cats)

@app.get("/days", response_class=PlainTextResponse)
def days():
    r = q("SELECT day FROM start")
    return str((today() - date.fromisoformat(r[0][0])).days) if r else ""

@app.get("/until", response_class=PlainTextResponse)
def until():
    dates = {r[0] for r in q("SELECT md FROM special")}
    for n in range(1500):
        if (today() + timedelta(n)).strftime("%m-%d") in dates:
            return str(n)
    return ""

@app.put("/start")
def set_start(day: date = Body(embed=True)):
    q("INSERT INTO start VALUES(1,%s) ON CONFLICT (id) DO UPDATE SET day=EXCLUDED.day", (day.isoformat(),))
    return {"ok": True}

@app.post("/dates")
def add_dates(dates: dict[str, str]):  # {"MM-DD": "why it's special"}, repeats yearly
    try:
        good = [(datetime.strptime("2000-" + d, "%Y-%m-%d").strftime("%m-%d"), clean(m)) for d, m in dates.items()]
    except ValueError:
        raise HTTPException(422, "use MM-DD")
    for row in good:
        q("INSERT INTO special VALUES(%s,%s) ON CONFLICT (md) DO UPDATE SET body=EXCLUDED.body", row)
    return {"ok": True}

@app.get("/dates")
def list_dates():
    return dict(q("SELECT md, body FROM special ORDER BY md"))

@app.delete("/dates/{md}")
def delete_date(md: str):
    q("DELETE FROM special WHERE md=%s", (md,))
    return {"ok": True}

@app.get("/next", response_class=PlainTextResponse)
def next_msg(c: str):
    if c == "secret":
        note = todays_note()
        if not note:
            raise HTTPException(404)
        return note
    rows = q("SELECT id, body FROM msg WHERE cat=%s ORDER BY shown, random()", (c,))
    if not rows:
        raise HTTPException(404)
    # pick from the least recently shown half, so recent ones rest
    i, body = random.choice(rows[:max(1, len(rows) // 2)])
    q("UPDATE msg SET shown=%s WHERE id=%s", (time.time(), i))
    return body

@app.post("/messages")
def add(category: str = Body(), messages: list[str] = Body()):
    cat = clean(category).lower()[:19]
    for m in messages:
        if clean(m):
            q("INSERT INTO msg(cat, body) VALUES(%s,%s)", (cat, clean(m)))
    return {"ok": True}

@app.get("/messages")
def list_all():
    return [{"id": i, "category": c, "message": b} for i, c, b in q("SELECT id, cat, body FROM msg ORDER BY cat, id")]

@app.delete("/messages/{mid}")
def delete(mid: int):
    q("DELETE FROM msg WHERE id=%s", (mid,))
    return {"ok": True}