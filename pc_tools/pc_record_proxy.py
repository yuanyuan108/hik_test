#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
PC端UDP录像代理。

使用方式：
1. 板卡继续把视频流发到PC的1234端口。
2. 本脚本在PC上监听1234端口，收到视频包后转发到本机1235端口。
3. VLC打开 udp://@:1235 进行实时预览。
4. 板卡GPIO25按下后，会向PC的56789端口发送控制命令。
5. 本脚本收到命令后，把接下来60秒的视频包保存成 .ts 文件。
"""

import argparse
import os
import select
import socket
import time
from datetime import datetime


CMD_MAGIC = "FH8862_PC_RECORD"
SCRIPT_DIR = os.path.dirname(os.path.abspath(__file__))


def enable_reuse(sock):
    """允许端口快速复用，减少脚本重启后端口占用的问题。"""
    sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    if hasattr(socket, "SO_REUSEPORT"):
        try:
            sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEPORT, 1)
        except OSError:
            pass


def bind_udp(port, bind_ip):
    """创建并绑定一个UDP socket。"""
    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    enable_reuse(sock)
    sock.bind((bind_ip, port))
    return sock


def parse_duration(text, default_duration):
    """从命令字符串中解析 duration=60；解析失败就使用默认60秒。"""
    for part in text.replace(",", " ").split():
        if part.startswith("duration="):
            try:
                value = int(part.split("=", 1)[1])
                if value > 0:
                    return value
            except ValueError:
                pass
    return default_duration


def open_record_file(save_dir):
    """创建录像文件，文件名里带时间，避免覆盖上一次结果。"""
    os.makedirs(save_dir, exist_ok=True)
    name = datetime.now().strftime("pc_record_%Y%m%d_%H%M%S.ts")
    path = os.path.join(save_dir, name)
    return open(path, "wb", buffering=0), path


def close_record(record_fp, record_path):
    """关闭录像文件，并打印保存路径。"""
    if record_fp:
        record_fp.close()
        print("[pc_record] saved:", record_path)


def write_time_sync_file(path):
    """把PC当前时间写给板卡启动脚本使用。"""
    now = datetime.now()
    text_time = now.strftime("%Y-%m-%d %H:%M:%S")
    busybox_time = now.strftime("%Y.%m.%d-%H:%M:%S")
    epoch_time = str(int(time.time()))
    tmp_path = path + ".tmp"

    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(tmp_path, "w", encoding="ascii") as fp:
        fp.write(text_time + "\n")
        fp.write(busybox_time + "\n")
        fp.write(epoch_time + "\n")
    os.replace(tmp_path, path)


def main():
    parser = argparse.ArgumentParser(description="FH8862 PC端60秒录像代理")
    parser.add_argument("--bind-ip", default="0.0.0.0", help="监听IP，默认监听所有网卡")
    parser.add_argument("--stream-port", type=int, default=1234, help="板卡视频流进入PC的端口")
    parser.add_argument("--preview-host", default="127.0.0.1", help="转发给VLC的目标IP")
    parser.add_argument("--preview-port", type=int, default=1235, help="转发给VLC的目标端口")
    parser.add_argument("--cmd-port", type=int, default=56789, help="GPIO25控制命令端口")
    parser.add_argument("--duration", type=int, default=60, help="默认录像秒数")
    parser.add_argument("--save-dir", default=os.path.join(SCRIPT_DIR, "pc_records"), help="录像保存目录")
    parser.add_argument("--time-file", default=os.path.join(SCRIPT_DIR, "time_sync.txt"), help="写给板卡的自动校时文件")
    parser.add_argument("--time-interval", type=float, default=1.0, help="自动校时文件刷新间隔，单位秒")
    args = parser.parse_args()

    stream_sock = bind_udp(args.stream_port, args.bind_ip)
    cmd_sock = bind_udp(args.cmd_port, args.bind_ip)
    forward_sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    preview_addr = (args.preview_host, args.preview_port)

    record_fp = None
    record_path = ""
    record_until = 0.0
    next_time_write = 0.0

    print("[pc_record] stream listen :{} -> VLC udp://@:{}".format(args.stream_port, args.preview_port))
    print("[pc_record] command listen :{}".format(args.cmd_port))
    print("[pc_record] save dir:", os.path.abspath(args.save_dir))
    print("[pc_record] time sync file:", os.path.abspath(args.time_file))
    print("[pc_record] waiting for GPIO25 command...")

    try:
        while True:
            now = time.monotonic()
            if now >= next_time_write:
                write_time_sync_file(args.time_file)
                next_time_write = now + args.time_interval

            if record_fp and now >= record_until:
                close_record(record_fp, record_path)
                record_fp = None
                record_path = ""

            timeout = 0.2
            if record_fp:
                timeout = min(timeout, max(record_until - now, 0.0))

            readable, _, _ = select.select([stream_sock, cmd_sock], [], [], timeout)
            for sock in readable:
                if sock is cmd_sock:
                    data, addr = cmd_sock.recvfrom(1024)
                    text = data.decode("utf-8", errors="ignore").strip()
                    if CMD_MAGIC not in text:
                        print("[pc_record] ignore command from {}: {}".format(addr, text))
                        continue

                    if record_fp:
                        print("[pc_record] already recording, ignore new command")
                        continue

                    duration = parse_duration(text, args.duration)
                    record_fp, record_path = open_record_file(args.save_dir)
                    record_until = time.monotonic() + duration
                    print("[pc_record] start {} seconds -> {}".format(duration, record_path))
                    continue

                packet, _ = stream_sock.recvfrom(65535)

                # 持续转发给VLC预览。VLC请打开 udp://@:1235，而不是直接打开1234。
                forward_sock.sendto(packet, preview_addr)

                # 只有收到GPIO25控制命令后，才把视频包写入文件。
                if record_fp:
                    record_fp.write(packet)

    except KeyboardInterrupt:
        print("\n[pc_record] stop")
    finally:
        close_record(record_fp, record_path)
        stream_sock.close()
        cmd_sock.close()
        forward_sock.close()


if __name__ == "__main__":
    main()
