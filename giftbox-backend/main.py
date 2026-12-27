import os, random, sqlite3, time, unicodedata
from datetime import date, datetime
from zoneinfo import ZoneInfo
from fastapi import FastAPI, Header, HTTPException, Depends, Body
from fastapi.responses import PlainTextResponse

KEY = os.environ["KEY"]
DB = os.getenv("DB", "/data/box.db")

def q(sql, args=()):
    con = sqlite3.connect(DB)
    with con:
        rows = con.execute(sql, args).fetchall()
    con.close()
    return rows

q("CREATE TABLE IF NOT EXISTS msg(id INTEGER PRIMARY KEY, cat TEXT, body TEXT, shown REAL DEFAULT 0)")

q("CREATE TABLE IF NOT EXISTS special(md TEXT PRIMARY KEY)")
q("CREATE TABLE IF NOT EXISTS start(id INTEGER PRIMARY KEY, day TEXT)")

def today():
    return datetime.now(ZoneInfo(os.getenv("TZ_NAME", "UTC"))).date()

def auth(x_key: str = Header()):
    if x_key != KEY:
        raise HTTPException(401)

app = FastAPI(dependencies=[Depends(auth)])

def clean(s):  # the OLED font is ASCII only
    s = s.translate(str.maketrans({"’": "'", "‘": "'", "“": '"', "”": '"', "—": "-", "–": "-", "…": "..."}))
    return unicodedata.normalize("NFKD", s).encode("ascii", "ignore").decode().strip()

@app.get("/categories", response_class=PlainTextResponse)
def categories():
    special = q("SELECT 1 FROM special WHERE md=?", (today().strftime("%m-%d"),))
    cats = [r[0] for r in q("SELECT DISTINCT cat FROM msg ORDER BY cat")]
    if "secret" in cats:
        cats.remove("secret")
        if special:
            cats.insert(0, "secret")
    return "\n".join(cats)

@app.get("/days", response_class=PlainTextResponse)
def days():
    r = q("SELECT day FROM start")
    return str((today() - date.fromisoformat(r[0][0])).days) if r else ""

@app.put("/start")
def set_start(day: date = Body(embed=True)):
    q("INSERT OR REPLACE INTO start VALUES(1,?)", (day.isoformat(),))
    return {"ok": True}

@app.post("/dates")
def add_dates(dates: list[str] = Body()):  # "MM-DD", repeats yearly
    try:
        good = [datetime.strptime("2000-" + d, "%Y-%m-%d").strftime("%m-%d") for d in dates]
    except ValueError:
        raise HTTPException(422, "use MM-DD")
    for d in good:
        q("INSERT OR IGNORE INTO special VALUES(?)", (d,))
    return {"ok": True}

@app.get("/dates")
def list_dates():
    return [r[0] for r in q("SELECT md FROM special ORDER BY md")]

@app.delete("/dates/{md}")
def delete_date(md: str):
    q("DELETE FROM special WHERE md=?", (md,))
    return {"ok": True}

@app.get("/next", response_class=PlainTextResponse)
def next_msg(c: str):
    rows = q("SELECT id, body FROM msg WHERE cat=? ORDER BY shown, random()", (c,))
    if not rows:
        raise HTTPException(404)
    # pick from the least recently shown half, so recent ones rest
    i, body = random.choice(rows[:max(1, len(rows) // 2)])
    q("UPDATE msg SET shown=? WHERE id=?", (time.time(), i))
    return body

@app.post("/messages")
def add(category: str = Body(), messages: list[str] = Body()):
    cat = clean(category).lower()[:19]
    for m in messages:
        if clean(m):
            q("INSERT INTO msg(cat, body) VALUES(?,?)", (cat, clean(m)))
    return {"ok": True}

@app.get("/messages")
def list_all():
    return [{"id": i, "category": c, "message": b} for i, c, b in q("SELECT id, cat, body FROM msg ORDER BY cat, id")]

@app.delete("/messages/{mid}")
def delete(mid: int):
    q("DELETE FROM msg WHERE id=?", (mid,))
    return {"ok": True}