# relay/fake_agv.py — 진짜 AGV가 오기 전까지 쓰는 시험용 AGV
# 글자를 치고 Enter:  m 수동/자동  b 배터리 한 칸 감소  e 선 이탈(E20)
#                     x GO 무시 켜기/끄기  s STOP 무시 켜기/끄기  p alive 멈춤/다시  q 정상 종료
#                     l 사람이 출발 칸으로 옮기고 AGV 프로그램을 다시 켬 (HMI 정지나 선 이탈 뒤)
#                     w 다음 도착 때 한 칸 지나쳐 섬 (공정 건너뜀)
import json, os, random, sys, threading, time
import paho.mqtt.client as mqtt

CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "mqtt_config.json"), encoding="utf-8"))
DRIVE_S = float(sys.argv[1]) if len(sys.argv) > 1 else 3.0   # 도착까지 걸리는 시간(초)
st = {"mv": 0, "mode": "AUTO", "batLv": 5, "at": "LOAD"}   # 출발 칸에 놓고 켠 것으로 본다
ignore_go = ignore_stop = pause_alive = False
fault = skip = False                  # 선 이탈로 멈춤 / 다음 도착 때 한 칸 지나침
STOPS = ["LOAD", "P1", "P2", "P3", "P4", "INSP"]
BOOT = random.randint(10000, 99999)   # 켤 때마다 바뀌는 번호
outbox = {}                           # ACK를 기다리는 사건
ev_n, alive_seq, trip = 0, 0, 0
seen, lock = set(), threading.RLock()

def event(ev, **kw):
    global ev_n
    ev_n += 1
    d = {"boot": BOOT, "n": ev_n, "k": ev, **kw}
    outbox[ev_n] = d
    if client.is_connected():                      # 끊긴 동안은 resend가 붙은 뒤에 보낸다
        client.publish("agv/1/event", json.dumps(d), qos=1)
    print("보냄", d, flush=True)

def resend():
    while True:
        time.sleep(1)
        with lock:
            if client.is_connected():
                for n in sorted(outbox):          # 일어난 순서대로
                    client.publish("agv/1/event", json.dumps(outbox[n]), qos=1)
                    print("다시 보냄", outbox[n], flush=True)

def restart():
    # 프로그램을 다시 켠 것과 같다: 새 boot, 번호는 1부터, 출발 칸에 선 채로 GO를 기다린다
    global BOOT, ev_n, trip, fault, skip
    client.publish("agv/1/link", json.dumps({"up": 0}), qos=1, retain=True)
    BOOT, ev_n, trip, fault, skip = random.randint(10000, 99999), 0, trip + 1, False, False
    outbox.clear()
    seen.clear()
    st.update(mv=0, at="LOAD", mode="AUTO")
    client.publish("agv/1/link", json.dumps({"up": 1}), qos=1, retain=True)
    event("BOOT", at="LOAD")

def arrive(my_trip, to):
    global skip
    with lock:
        if my_trip == trip and st["mv"] == 1:      # 그사이 STOP이 왔으면 도착하지 않음
            if skip:
                skip, to = False, STOPS[(STOPS.index(to) + 1) % len(STOPS)]
            st.update(mv=0, at=to)
            event("STOPPED", at=to)

def on_message(c, u, msg):
    global trip
    d = json.loads(msg.payload)
    if d["k"] == "ACK":                            # 엣지가 내 사건을 적었다
        if d.get("boot") == BOOT:
            with lock:
                outbox.pop(d["re"], None)
        return
    if d["k"] == "STOP" and ignore_stop:           # 시험용: 못 들은 척
        return
    c.publish("agv/1/event", json.dumps({"k": "ACK", "boot": BOOT, "re": d["n"]}), qos=1)
    if d["n"] in seen:                             # 두 번째면 답만 하고 끝
        return
    seen.add(d["n"])
    print("받음", d, flush=True)
    with lock:
        if d["k"] == "GO" and not ignore_go and not fault:   # 선 이탈 뒤에는 다시 켤 때까지 출발하지 않는다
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
            client.publish("agv/1/alive", json.dumps({"seq": alive_seq, "mv": st["mv"], "at": st["at"], "mode": st["mode"],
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
with lock:
    event("BOOT", at="LOAD")                       # 아직 안 붙었으면 resend가 다시 보낸다
threading.Thread(target=alive, daemon=True).start()
threading.Thread(target=resend, daemon=True).start()

for line in sys.stdin:
    key = line.strip()
    with lock:
        if key == "m":
            st["mode"] = "MANUAL" if st["mode"] == "AUTO" else "AUTO"
            event("MODE", mode=st["mode"])
        elif key == "b":
            st["batLv"] = max(1, st["batLv"] - 1); print("batLv", st["batLv"])
        elif key == "e":
            trip += 1; fault = True; st.update(mv=0, at=None); event("E20", why="시험: 선 놓침")
        elif key == "l":
            restart()
        elif key == "w":
            skip = True; print("다음 도착 때 한 칸 지나침")
        elif key == "x":
            ignore_go = not ignore_go; print("GO 무시", ignore_go)
        elif key == "s":
            ignore_stop = not ignore_stop; print("STOP 무시", ignore_stop)
        elif key == "p":
            pause_alive = not pause_alive; print("alive 멈춤", pause_alive)
        elif key == "q":
            break
client.publish("agv/1/link", json.dumps({"up": 0}), qos=1, retain=True).wait_for_publish(2)
client.disconnect()
