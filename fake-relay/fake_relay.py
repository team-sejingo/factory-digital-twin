# -*- coding: utf-8 -*-
"""
실습 07 가짜 중계 (fake relay)

진짜 중계 프로그램(웹캠 ArUco 좌표 + MQTT agv/1/pose 중계)이 언리얼에 보낼 UDP를 흉내 낸다.
  cam  10Hz  {"t":"cam","seq":1204,"x":412.5,"y":233.0,"yaw":87.2,"ok":1}
  pose  5Hz  {"t":"pose","seq":123,"mode":"AUTO","mv":1,"wa":null,"to":"P3","batV":11.4,"batLv":4}
  hb    1Hz  {"t":"hb","cam":1,"mqtt":1}

AGV가 어디로 가는지 정하는 방법 두 가지
  follow (기본) : 가짜 서버(fake-server) GET /state 의 agv at·to·mv 를 따라 움직인다.
                  공정 상태와 AGV 위치가 같은 시나리오로 맞물린다.
  loop          : 서버 없이 혼자 한 바퀴씩 돈다 (Mock 모드에서 쓸 때).
  follow 인데 서버가 꺼져 있으면 그 자리에 서서 기다린다.

실행 (파이썬 3.8 이상, 설치할 패키지 없음)
  python fake_relay.py                 # follow
  python fake_relay.py --mode loop
  python fake_relay.py --noise 0       # 마커 떨림 없이
  python fake_relay.py --no-cam        # pose만 보냄. 웹캠 위치는 진짜 웹캠(relay/relay_cam.py)이 보낼 때

실행 중 키 (창을 클릭해 두고 누름. Windows가 아니면 글자를 치고 Enter)
  h  마커 가리기 / 보이기          → cam ok:0, 1초 뒤 "위치 확인 안 됨"
  p  pose 멈춤 / 다시              → 0.6초 뒤 이동 표시 멈춤, 2초 뒤 AGV 끊김
  c  웹캠 끄기 / 켜기              → cam 안 보냄, hb cam:0
  m  AUTO / MANUAL
  b  배터리 한 칸 줄이기
  o  늦게 온 데이터그램 하나 보내기  → 언리얼이 버려야 정상 (AGV가 튀지 않음)
  q  끝내기                         → 2초 뒤 "중계 끊김"

맵 좌표 설정은 Config/DefaultGame.ini 의 [/Script/FactoryTwin.TwinBridgeSubsystem] 과 같아야 한다.
ini를 바꾸면 아래 MAP_* 네 줄도 같은 값으로 바꾼다.
"""

import argparse
import json
import math
import random
import socket
import sys
import threading
import time
import urllib.request

# ---------------- 맵 설정 (DefaultGame.ini와 같게) ----------------
MAP_ORIGIN_LAYOUT_CM = (0.0, 139.0)   # MapOriginLayoutCm
LAYOUT_CM_PER_MM = 0.099              # LayoutCmPerMm
MAP_Y_UP = True                       # bMapYUp
YAW_OFFSET_DEG = 0.0                  # YawOffsetDeg

STATIONS = ["LOAD", "P1", "P2", "P3", "P4", "INSP"]

# ---------------- 경로 (FactoryMap::BuildPath 와 같은 배치도 좌표, cm) ----------------
CORNER_R = 14.0


def build_path():
    points = []   # (x, y)
    stops = {}    # 이름 -> 점 번호

    def add(x, y, stop=None):
        points.append((x, y))
        if stop:
            stops[stop] = len(points) - 1

    def arc(cx, cy, from_deg, to_deg):
        for i in range(1, 7):
            rad = math.radians(from_deg + (to_deg - from_deg) * i / 6.0)
            add(cx + CORNER_R * math.cos(rad), cy + CORNER_R * math.sin(rad))

    add(50.0, 15.0, "LOAD")
    add(29.0, 15.0)
    arc(29.0, 29.0, -90.0, -180.0)
    add(15.0, 38.87, "P1")
    add(15.0, 67.5, "P2")
    add(15.0, 71.0)
    arc(29.0, 71.0, 180.0, 90.0)
    add(38.87, 85.0, "P3")
    add(67.5, 85.0, "P4")
    add(71.0, 85.0)
    arc(71.0, 71.0, 90.0, 0.0)
    add(85.0, 43.63, "INSP")
    add(85.0, 29.0)
    arc(71.0, 29.0, 0.0, -90.0)
    points.append(points[0])  # 닫힌 고리

    cum = [0.0]
    for a, b in zip(points, points[1:]):
        cum.append(cum[-1] + math.dist(a, b))
    stop_dist = {name: cum[i] for name, i in stops.items()}
    return points, cum, stop_dist


POINTS, CUM, STOP_DIST = build_path()
LOOP_LEN = CUM[-1]


def at_distance(d):
    """경로 거리(cm) → 배치도 (x, y), 진행 방향(도)"""
    d = d % LOOP_LEN
    for i in range(len(POINTS) - 1):
        if CUM[i + 1] >= d:
            (x0, y0), (x1, y1) = POINTS[i], POINTS[i + 1]
            seg = CUM[i + 1] - CUM[i]
            t = 0.0 if seg <= 0 else (d - CUM[i]) / seg
            heading = math.degrees(math.atan2(y1 - y0, x1 - x0))
            return x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, heading
    x, y = POINTS[-1]
    return x, y, 0.0


def forward(from_d, to_d):
    """진행 방향(반시계)으로 잰 거리"""
    d = (to_d - from_d) % LOOP_LEN
    return 0.0 if d > LOOP_LEN - 0.05 else d


def layout_to_mm(x, y, heading):
    """배치도 cm → 웹캠 맵 mm (TwinBridgeSubsystem::LayoutCmToMapMm 의 계산)"""
    ox, oy = MAP_ORIGIN_LAYOUT_CM
    mx = (x - ox) / LAYOUT_CM_PER_MM
    my = (oy - y) / LAYOUT_CM_PER_MM if MAP_Y_UP else (y - oy) / LAYOUT_CM_PER_MM
    yaw = heading - YAW_OFFSET_DEG
    yaw = -yaw if MAP_Y_UP else yaw
    yaw = (yaw + 180.0) % 360.0 - 180.0
    return mx, my, yaw


# ---------------- AGV 흉내 ----------------
class Agv:
    def __init__(self, travel_s):
        self.travel_s = travel_s
        self.lock = threading.Lock()
        self.dist = STOP_DIST["LOAD"]
        self.at = "LOAD"
        self.to = "P1"
        self.moving = False
        self.move_from = self.dist
        self.move_len = 0.0
        self.move_start = 0.0
        self.mode = "AUTO"
        self.bat_lv = 5

    def start_move(self, at, to):
        """at → to 로 출발 (travel_s 초에 도착하는 속도)"""
        self.at, self.to, self.moving = at, to, True
        self.move_from = self.dist
        self.move_len = forward(self.dist, STOP_DIST[to])
        self.move_start = time.monotonic()

    def stop_at(self, at, to):
        """현장이 at 에 섰다고 함. 아직 덜 왔으면 0.3초 안에 마저 붙음"""
        if self.moving or self.at != at:
            self.move_from = self.dist
            self.move_len = forward(self.dist, STOP_DIST[at])
            self.move_start = time.monotonic() - (self.travel_s - 0.3)  # 남은 0.3초
            self.at = at
        self.to, self.moving = to, False

    def update(self):
        if self.move_len <= 0:
            return
        t = min(1.0, (time.monotonic() - self.move_start) / self.travel_s)
        self.dist = (self.move_from + self.move_len * t) % LOOP_LEN
        if t >= 1.0:
            self.move_len = 0.0
            self.dist = STOP_DIST[self.to if self.moving else self.at]

    def battery_volt(self):
        return [0.0, 10.2, 10.6, 11.0, 11.4, 11.8][max(0, min(5, self.bat_lv))]


def follow_server(agv, server, stop_event, state):
    """가짜 서버 /state 의 agv at·to·mv 를 0.2초마다 읽어 따라감"""
    url = server.rstrip("/") + "/state"
    while not stop_event.is_set():
        try:
            with urllib.request.urlopen(url, timeout=1.0) as r:
                a = json.loads(r.read().decode("utf-8")).get("agv") or {}
            at, to, mv = a.get("at"), a.get("to"), a.get("mv")
            if mv is None:
                mv = 1 if "MOVING" in str(a.get("seen", "")) else 0
            with agv.lock:
                if mv and to in STOP_DIST:
                    if not agv.moving or agv.to != to:
                        agv.start_move(at if at in STOP_DIST else agv.at, to)  # 달리는 중 at은 null
                elif not mv and at in STOP_DIST:
                    if agv.moving or agv.at != at:
                        if at == "LOAD" and agv.at != "LOAD":
                            agv.bat_lv = max(1, agv.bat_lv - 1)  # 한 바퀴마다 한 칸
                        agv.stop_at(at, to if to in STOP_DIST else at)
                elif not mv and agv.moving:      # 길 중간 STOP: 그 자리에 섬
                    agv.update()
                    agv.moving, agv.move_len = False, 0.0
            if not state["server_ok"]:
                print("\n[relay] 서버 /state 받음 · AGV를 따라 움직입니다")
            state["server_ok"] = True
        except Exception:
            if state["server_ok"]:
                print("\n[relay] 서버 /state 실패 · AGV는 그 자리에서 기다립니다")
            state["server_ok"] = False
        stop_event.wait(0.2)


def loop_alone(agv, stop_event):
    """서버 없이 혼자 돈다. 서는 시간은 fake-server 시나리오와 같게"""
    i = 0
    while not stop_event.is_set():
        here = STATIONS[i]
        dwell = (1.0 + 2.0 + 1.0 + 0.3) if here == "LOAD" else (1.0 + 5.0 + 1.0 + 0.3)
        if stop_event.wait(dwell):
            return
        nxt = STATIONS[(i + 1) % len(STATIONS)]
        with agv.lock:
            agv.start_move(here, nxt)
        if stop_event.wait(agv.travel_s):
            return
        with agv.lock:
            if nxt == "LOAD":
                agv.bat_lv = max(1, agv.bat_lv - 1)
            agv.stop_at(nxt, STATIONS[(i + 2) % len(STATIONS)])
        i = (i + 1) % len(STATIONS)


# ---------------- 키 입력 ----------------
def key_reader(queue):
    try:
        import msvcrt  # Windows
        while True:
            ch = msvcrt.getwch()
            queue.append(ch.lower())
            if ch.lower() == "q":
                return
    except ImportError:
        for line in sys.stdin:
            for ch in line.strip().lower():
                queue.append(ch)
            if "q" in line.lower():
                return


# ---------------- 보내기 ----------------
def main():
    ap = argparse.ArgumentParser(description="실습 07 가짜 중계")
    ap.add_argument("--mode", choices=["follow", "loop"], default="follow")
    ap.add_argument("--server", default="http://127.0.0.1:8080", help="follow 모드에서 읽을 /state 서버")
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=47800, help="언리얼 ListenPort")
    ap.add_argument("--travel", type=float, default=4.0, help="정지 지점 사이 이동 시간(초). fake-server TRAVEL_S 와 같게")
    ap.add_argument("--noise", type=float, default=2.0, help="마커 떨림 ±mm (0이면 없음)")
    ap.add_argument("--seconds", type=float, default=0.0, help="이 시간 뒤 스스로 끝냄 (0 = 끝까지)")
    ap.add_argument("--no-cam", action="store_true", help="cam·hb를 보내지 않고 pose만 (relay_cam.py와 같이 쓸 때)")
    args = ap.parse_args()

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    dest = (args.host, args.port)

    agv = Agv(args.travel)
    stop_event = threading.Event()
    state = {"server_ok": False}

    if args.mode == "follow":
        worker = threading.Thread(target=follow_server, args=(agv, args.server, stop_event, state), daemon=True)
    else:
        worker = threading.Thread(target=loop_alone, args=(agv, stop_event), daemon=True)
    worker.start()

    keys = []
    threading.Thread(target=key_reader, args=(keys,), daemon=True).start()

    print(f"[relay] UDP → {dest[0]}:{dest[1]} · 모드 {args.mode}" + (f" ({args.server}/state)" if args.mode == "follow" else ""))
    print("[relay] 정지 지점의 웹캠 맵 좌표 (언리얼 twin.bridge.stops 와 같아야 함)")
    for name in STATIONS:
        x, y, h = at_distance(STOP_DIST[name])
        mx, my, _ = layout_to_mm(x, y, h)
        print(f"         {name:<4} x {mx:5.0f} · y {my:5.0f} mm")
    print("[relay] 키: h 마커 가리기 · p pose 멈춤 · c 웹캠 끄기 · m 수동/자동 · b 배터리 · o 늦은 데이터그램 · q 끝")

    def send(obj):
        sock.sendto(json.dumps(obj, separators=(",", ":")).encode("utf-8"), dest)

    cam_seq, pose_seq = 0, 0
    hidden, pose_paused, cam_off = False, False, False
    last = (0.0, 0.0, 0.0)
    t0 = time.monotonic()
    next_cam = next_pose = next_hb = next_print = t0

    try:
        while True:
            now = time.monotonic()
            if args.seconds and now - t0 >= args.seconds:
                break

            while keys:
                k = keys.pop(0)
                if k == "q":
                    raise KeyboardInterrupt
                if k == "h":
                    hidden = not hidden
                    print(f"\n[relay] 마커 {'가림 (ok:0)' if hidden else '보임'}")
                elif k == "p":
                    pose_paused = not pose_paused
                    print(f"\n[relay] pose {'멈춤' if pose_paused else '다시 보냄'}")
                elif k == "c":
                    cam_off = not cam_off
                    print(f"\n[relay] 웹캠 {'꺼짐 (cam 안 보냄, hb cam:0)' if cam_off else '켜짐'}")
                elif k == "m":
                    with agv.lock:
                        agv.mode = "MANUAL" if agv.mode == "AUTO" else "AUTO"
                    print(f"\n[relay] 운전 {agv.mode}")
                elif k == "b":
                    with agv.lock:
                        agv.bat_lv = max(1, agv.bat_lv - 1)
                    print(f"\n[relay] 배터리 {agv.bat_lv}칸")
                elif k == "o":
                    # 지난 번호(seq - 5)로 엉뚱한 좌표를 보낸다. 언리얼이 버리면 AGV가 튀지 않음
                    send({"t": "cam", "seq": max(1, cam_seq - 5), "x": 0.0, "y": 0.0, "yaw": 0.0, "ok": 1})
                    print(f"\n[relay] 늦은 cam 보냄 (seq {max(1, cam_seq - 5)}, x 0 · y 0)")

            with agv.lock:
                agv.update()
                x, y, heading = at_distance(agv.dist)

            if now >= next_cam:
                next_cam += 0.1
                if not cam_off and not args.no_cam:
                    cam_seq += 1
                    if hidden:
                        mx, my, yaw = last
                        send({"t": "cam", "seq": cam_seq, "x": round(mx, 1), "y": round(my, 1), "yaw": round(yaw, 1), "ok": 0})
                    else:
                        mx, my, yaw = layout_to_mm(x, y, heading)
                        if args.noise > 0:
                            mx += random.uniform(-args.noise, args.noise)
                            my += random.uniform(-args.noise, args.noise)
                            yaw += random.uniform(-0.5, 0.5)
                        last = (mx, my, yaw)
                        send({"t": "cam", "seq": cam_seq, "x": round(mx, 1), "y": round(my, 1), "yaw": round(yaw, 1), "ok": 1})

            if now >= next_pose:
                next_pose += 0.2
                if not pose_paused:
                    pose_seq += 1
                    with agv.lock:
                        wa = None if agv.moving else STATIONS.index(agv.at)
                        send({"t": "pose", "seq": pose_seq, "mode": agv.mode, "mv": 1 if agv.moving else 0,
                              "wa": wa, "to": agv.to, "batV": agv.battery_volt(), "batLv": agv.bat_lv})

            if now >= next_hb:
                next_hb += 1.0
                if not args.no_cam:
                    send({"t": "hb", "cam": 0 if cam_off else 1, "mqtt": 1})

            if now >= next_print:
                next_print += 0.5
                with agv.lock:
                    where = f"{agv.at}→{agv.to}" if agv.moving else f"{agv.at} 정차"
                mx, my, yaw = last
                sys.stdout.write(f"\r[relay] cam {cam_seq:5d} · pose {pose_seq:4d} · {where:<10} · x {mx:5.0f} y {my:5.0f} yaw {yaw:5.0f}   ")
                sys.stdout.flush()

            time.sleep(0.01)
    except KeyboardInterrupt:
        pass
    finally:
        stop_event.set()
        sock.close()
        print("\n[relay] 끝 (언리얼은 2초 뒤 '중계 끊김')")


if __name__ == "__main__":
    main()
