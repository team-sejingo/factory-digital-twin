# relay/fake_agv.py — 진짜 AGV가 오기 전까지 쓰는 시험용 AGV
# 글자를 치고 Enter:  m 수동/자동  b 배터리 한 칸 감소  e 선 이탈(E20)
#                     x GO 무시 켜기/끄기  p alive 멈춤/다시  q 정상 종료
import json, os, random, sys, threading, time
import paho.mqtt.client as mqtt

CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "mqtt_config.json"), encoding="utf-8"))
DRIVE_S = float(sys.argv[1]) if len(sys.argv) > 1 else 3.0   # 도착까지 걸리는 시간(초)
st = {"mv": 0, "mode": "AUTO", "batLv": 5, "at": None}
ignore_go = pause_alive = False
ev_n, alive_seq, trip = 0, 0, 0
seen, lock = set(), threading.RLock()

def event(ev, **kw):
    global ev_n
    ev_n += 1
    d = {"n": ev_n, "ev": ev, **kw}
    client.publish("agv/1/event", json.dumps(d), qos=1)
    print("보냄", d, flush=True)

def arrive(my_trip, to):
    with lock:
        if my_trip == trip and st["mv"] == 1:      # 그사이 STOP이 왔으면 도착하지 않음
            st.update(mv=0, at=to)
            event("STOPPED", at=to)

def on_message(c, u, msg):
    global trip
    d = json.loads(msg.payload)
    if msg.topic != "agv/1/cmd" or d["n"] in seen:
        return
    seen.add(d["n"])
    print("받음", d, flush=True)
    with lock:
        if d["k"] == "GO" and not ignore_go:
            trip += 1
            st.update(mv=1, at=None)
            event("STARTED", re=d["n"])
            threading.Timer(DRIVE_S, arrive, (trip, d["to"])).start()
        elif d["k"] == "STOP":
            trip += 1
            st["mv"] = 0
            event("STOPPED", at=st["at"])          # 길 중간이면 at은 null

def on_connect(c, u, f, rc):
    print("브로커 연결", "됨" if rc == 0 else f"실패 {rc}", flush=True)
    c.subscribe("agv/1/cmd", qos=1)
    c.publish("agv/1/link", json.dumps({"up": 1}), qos=1, retain=True)

def alive():
    global alive_seq
    while True:
        if not pause_alive and client.is_connected():
            alive_seq += 1
            v = round(10.2 + st["batLv"] * 0.4 - st["mv"] * 0.4 + random.uniform(-0.1, 0.1), 1)
            client.publish("agv/1/alive", json.dumps({"seq": alive_seq, "mv": st["mv"], "mode": st["mode"],
                                                      "batLv": st["batLv"], "batV": v}), qos=0)
        time.sleep(1)

if hasattr(mqtt, "CallbackAPIVersion"):
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION1, client_id="agv-1")
else:
    client = mqtt.Client(client_id="agv-1")
client.will_set("agv/1/link", json.dumps({"up": 0}), qos=1, retain=True)
client.on_connect, client.on_message = on_connect, on_message
client.reconnect_delay_set(1, 5)
client.connect_async(CFG["mqtt_host"], CFG["mqtt_port"], keepalive=10)
client.loop_start()
threading.Thread(target=alive, daemon=True).start()

for line in sys.stdin:
    key = line.strip()
    with lock:
        if key == "m":
            st["mode"] = "MANUAL" if st["mode"] == "AUTO" else "AUTO"
            event("MODE", mode=st["mode"])
        elif key == "b":
            st["batLv"] = max(1, st["batLv"] - 1); print("batLv", st["batLv"])
        elif key == "e":
            trip += 1; st["mv"] = 0; event("E20")
        elif key == "x":
            ignore_go = not ignore_go; print("GO 무시", ignore_go)
        elif key == "p":
            pause_alive = not pause_alive; print("alive 멈춤", pause_alive)
        elif key == "q":
            break
client.publish("agv/1/link", json.dumps({"up": 0}), qos=1, retain=True).wait_for_publish(2)
client.disconnect()
