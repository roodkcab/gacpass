#!/usr/bin/env python3
"""单机启动两个独立的 GACPASS_HOME 实例，完成配对和双向同步。

用法：two_instances.py <SyncTool 的路径>
任何一步与预期不符都以非 0 退出。
"""
import os
import re
import socket
import subprocess
import sys
import tempfile
import time


class Device:
    def __init__(self, tool, home, password):
        self.password = password
        with socket.socket() as probe:
            probe.bind(("127.0.0.1", 0))
            self.port = probe.getsockname()[1]
        self.process = subprocess.Popen(
            [tool], env=dict(os.environ, GACPASS_HOME=home), text=True, encoding="utf-8",
            stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        self.do("unlock " + password)

    def ask(self, command):
        self.process.stdin.write(command + "\n")
        self.process.stdin.flush()
        return self.process.stdout.readline().rstrip("\n")

    def do(self, command):
        reply = self.ask(command)
        assert reply == "ok", f"{command.split()[0]}: {reply}"

    def close(self):
        self.process.stdin.close()
        self.process.wait(10)


def wait(what, condition, seconds=30):
    deadline = time.monotonic() + seconds
    while not condition():
        assert time.monotonic() < deadline, "等待超时：" + what
        time.sleep(0.05)


def check(what, actual, expected):
    assert actual == expected, f"{what}：实际 {actual!r}，预期 {expected!r}"
    print("PASS", what)


def code(device):
    return re.match(r"code=(\d*)", device.ask("pairing")).group(1)


def main(tool):
    with tempfile.TemporaryDirectory() as home_a, tempfile.TemporaryDirectory() as home_b:
        a = Device(tool, home_a, "Test-Master-A1")
        b = Device(tool, home_b, "Test-Master-B1")
        try:
            check("同步默认关闭", a.ask("status"), "Sync is off")
            a.do(f"enable {a.port}")
            b.do(f"enable {b.port}")
            a.do("add 邮箱🔑 甲 a-1")
            b.do("add 银行 乙 b-1")

            a.do("wait")
            b.do(f"pair 127.0.0.1:{a.port}")
            wait("两端显示短码", lambda: code(a) and code(b))
            check("两端短码相同且为 6 位", (code(a), len(code(a))), (code(b), 6))
            a.do("confirm")
            check("只有一端确认时不保存", a.ask("status"), "Sync: 0 of 0 devices connected")
            b.do("confirm")
            both = "邮箱🔑/甲/a-1;银行/乙/b-1;"
            wait("首次同步", lambda: a.ask("list") == both and b.ask("list") == both)
            check("首次双向同步后记录哈希一致", a.ask("hash"), b.ask("hash"))

            a.do("set 银行 password b-2")
            b.do("set 邮箱🔑 username 丙")
            changed = "邮箱🔑/丙/a-1;银行/乙/b-2;"
            wait("在线修改", lambda: a.ask("list") == changed and b.ask("list") == changed)
            check("在线双向修改后记录哈希一致", a.ask("hash"), b.ask("hash"))

            # a 锁定期间 b 改密码；a 重新解锁、b 还没连上时 a 改标题
            a.do("lock")
            wait("b 发现断开", lambda: "0 of 1" in b.ask("status"))
            b.do("set 邮箱🔑 password a-3")
            b.do("remove 银行")
            a.do("unlock " + a.password)
            a.do("set 邮箱🔑 title 新邮箱")
            merged = "新邮箱/丙/a-3;"
            wait("重连并合并", lambda: a.ask("list") == merged and b.ask("list") == merged)
            check("离线修改和删除合并后记录哈希一致", a.ask("hash"), b.ask("hash"))
            check("a 的状态", a.ask("status").split(" | ")[0], "Sync: 1 of 1 devices connected")
        finally:
            a.close()
            b.close()
    print("ALL PASS")


if __name__ == "__main__":
    main(sys.argv[1])
