# relay/relay_mqtt.py — 트윈 중계: 언리얼(UDP) ↔ 브로커(MQTT)
#   언리얼 → 47801  {"t":"req","n":1,"k":"STOP"}       → twin/1/report
#   twin/1/cmd      → 47800  {"t":"cmd","re":1,"ok":1}  → 언리얼
import json, os, socket, threading, time
import paho.mqtt.client as mqtt

CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "mqtt_config.json"), encoding="utf-8"))
UE_ADDR, MY_ADDR = ("127.0.0.1", 47800), ("127.0.0.1", 47801)
REPLY_WAIT_S = 3.0

sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
sock.bind(MY_ADDR)
sock.settimeout(0.5)
lock = threading.Lock()
pending = {}                  # 브로커로 보낸 번호 → (언리얼 번호, 보낸 시각)
next_n = int(time.time())     # 언리얼은 Play마다 1부터 시작하므로 번호를 새로 붙인다

def answer(ue_n, ok, why=None):
    d = {"t": "cmd", "re": ue_n, "ok": ok}
    if why:
        d["why"] = why
    sock.sendto(json.dumps(d).encode("utf-8"), UE_ADDR)
    print("답", d, flush=True)

def on_connect(c, u, f, rc):
    print("[mqtt] 연결", "됨" if rc == 0 else f"실패 {rc}", flush=True)
    c.subscribe("twin/1/cmd", qos=1)
    c.publish("twin/1/link", json.dumps({"up": 1}), qos=1, retain=True)

def on_message(c, u, msg):
    try:
        d = json.loads(msg.payload)
    except ValueError:
        return
    with lock:
        item = pending.pop(d.get("re"), None)
    if item:                  # 내가 보낸 요청의 답만 넘긴다
        answer(item[0], d.get("ok", 0), d.get("why"))

if hasattr(mqtt, "CallbackAPIVersion"):
    client = mqtt.Client(mqtt.CallbackAPIVersion.VERSION1, client_id="twin-relay-1")
else:
    client = mqtt.Client(client_id="twin-relay-1")
client.will_set("twin/1/link", json.dumps({"up": 0}), qos=1, retain=True)
client.on_connect, client.on_message = on_connect, on_message
client.reconnect_delay_set(1, 5)
client.connect_async(CFG["mqtt_host"], CFG["mqtt_port"], keepalive=10)
client.loop_start()
print("[relay] 언리얼 요청을 기다리는 중 · UDP 47801", flush=True)

try:
    while True:
        now = time.time()
        with lock:
            late = [n for n, (_, t0) in pending.items() if now - t0 > REPLY_WAIT_S]
            late = [pending.pop(n) for n in late]
        for ue_n, _ in late:
            answer(ue_n, 0, "EDGE_NO_REPLY")
        try:
            data, _ = sock.recvfrom(2048)
            d = json.loads(data)
        except socket.timeout:
            continue
        except (ConnectionResetError, ValueError):   # Windows: 언리얼이 꺼져 있을 때 나는 오류 / 깨진 글자
            continue
        if not isinstance(d, dict) or d.get("t") != "req":
            continue
        if not client.is_connected():                # 쌓아 두었다가 늦게 보내면 위험하므로 바로 거부
            answer(d.get("n"), 0, "BROKER_OFFLINE")
            continue
        next_n += 1
        out = {"n": next_n, "k": d.get("k")}
        if "to" in d:
            out["to"] = d["to"]
        with lock:
            pending[next_n] = (d.get("n"), now)
        client.publish("twin/1/report", json.dumps(out), qos=1)
        print("요청", out, flush=True)
except KeyboardInterrupt:
    client.publish("twin/1/link", json.dumps({"up": 0}), qos=1, retain=True).wait_for_publish(2)
    client.disconnect()
