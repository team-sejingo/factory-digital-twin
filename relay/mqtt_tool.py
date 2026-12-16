# relay/mqtt_tool.py — 확인용 도구
#   python mqtt_tool.py ping             브로커에 붙는지
#   python mqtt_tool.py sub "#"          오가는 메시지 모두 보기
#   python mqtt_tool.py req GO P1        트윈 요청을 브로커로 바로 (--n 7 로 번호 지정)
#   python mqtt_tool.py udp STOP         언리얼 흉내: relay_mqtt.py 로 UDP 요청
#   python mqtt_tool.py pub 토픽 글자    아무 글자나 보내기
import json, os, socket, sys, threading, time
import paho.mqtt.client as mqtt

CFG = json.load(open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "mqtt_config.json"), encoding="utf-8"))
HOST, PORT = CFG["mqtt_host"], CFG["mqtt_port"]

def make():
    if hasattr(mqtt, "CallbackAPIVersion"):
        return mqtt.Client(mqtt.CallbackAPIVersion.VERSION1)
    return mqtt.Client()

def connect(c):
    try:
        c.connect(HOST, PORT, keepalive=10)
    except ConnectionRefusedError:
        sys.exit(f"연결 거부 {HOST}:{PORT} → Pi에서 mosquitto가 켜졌는지, ss -ltn 주소를 보기")
    except OSError as e:
        sys.exit(f"닿지 않음 {HOST}:{PORT} ({e}) → 같은 공유기인지, IP가 맞는지 보기")

def send(topic, text):
    c = make(); connect(c); c.loop_start()
    c.publish(topic, text, qos=1).wait_for_publish(3)
    print("보냄", topic, text)
    c.disconnect(); c.loop_stop()

def main():
    args = sys.argv[1:] or ["help"]
    n = int(time.time() * 1000)
    if "--n" in args:
        i = args.index("--n"); n = int(args[i + 1]); del args[i:i + 2]
    cmd = args[0]
    if cmd == "ping":
        c, got = make(), threading.Event()
        c.on_connect = lambda c, u, f, rc: c.subscribe("test/ping")
        c.on_subscribe = lambda c, u, m, q: c.publish("test/ping", "hi")
        c.on_message = lambda c, u, m: got.set()
        connect(c); c.loop_start()
        print(f"OK · {HOST}:{PORT} 왕복 성공" if got.wait(3) else "붙었지만 메시지가 돌아오지 않음")
        c.disconnect(); c.loop_stop()
    elif cmd == "sub":
        c = make()
        c.on_connect = lambda c, u, f, rc: c.subscribe(args[1] if len(args) > 1 else "#", qos=1)
        c.on_message = lambda c, u, m: print(time.strftime("%H:%M:%S"), "(보관)" if m.retain else "      ",
                                             m.topic, m.payload.decode("utf-8", "replace"), flush=True)
        connect(c)
        try:
            c.loop_forever()
        except KeyboardInterrupt:
            pass
    elif cmd == "req":
        d = {"n": n, "k": args[1]}
        if len(args) > 2:
            d["to"] = args[2]
        send("twin/1/report", json.dumps(d))
    elif cmd == "udp":
        d = {"t": "req", "n": n % 100000, "k": args[1]}
        if len(args) > 2:
            d["to"] = args[2]
        socket.socket(socket.AF_INET, socket.SOCK_DGRAM).sendto(json.dumps(d).encode(), ("127.0.0.1", 47801))
        print("UDP 보냄", d)
    elif cmd == "pub":
        send(args[1], args[2])
    else:
        print("ping | sub 토픽 | req GO P1 | udp STOP | pub 토픽 글자")

if __name__ == "__main__":
    main()
