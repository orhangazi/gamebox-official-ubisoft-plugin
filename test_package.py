"""Offline checks without reading credentials, sending requests or opening Connect."""
from pathlib import Path
import json
import subprocess
import sys

exe = Path(sys.argv[1]).resolve()


def rpc(method, game, valid=True):
    request = dict(jsonrpc="2.0", id=41, method=method, params=dict(gameId=game))
    p = subprocess.run([str(exe)], input=json.dumps(request)+"\n", text=True,
                       encoding="utf8", capture_output=True, timeout=10)
    value = json.loads(p.stdout)
    assert value["id"] == 41 and value["jsonrpc"] == "2.0"
    assert (p.returncode == 0) == valid and ("error" in value) != valid
    return value.get("result")


assert rpc("launch", "123") == {"url":"uplay://launch/123/0"}
assert rpc("install", "123") == {"url":"uplay://install/123"}
for game in ("../1", "1/2", "0", "01", "abc", "12345678901"):
    rpc("install", game, False)
rpc("unsupported", "123", False)
print("Ubisoft package OK")
