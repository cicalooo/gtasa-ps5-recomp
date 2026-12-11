"""Host test stand-in for the console's payload loader (install_screen_test.sh):
listens on 127.0.0.1:PORT, takes one program per connection, runs it.
    fake_loader.py PORT WORKDIR
SPDX-License-Identifier: MIT"""
import os, socket, subprocess, sys

port, work = int(sys.argv[1]), sys.argv[2]
srv = socket.socket()
srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
srv.bind(("127.0.0.1", port))
srv.listen(4)
n = 0
while True:
    conn, _ = srv.accept()
    data = b""
    while True:
        chunk = conn.recv(65536)
        if not chunk:
            break
        data += chunk
    conn.close()
    n += 1
    path = os.path.join(work, f"payload{n}")
    with open(path, "wb") as f:
        f.write(data)
    os.chmod(path, 0o755)
    print(f"fake loader: running {len(data)} bytes", flush=True)
    subprocess.Popen([path], stdout=open(path + ".log", "w"), stderr=subprocess.STDOUT)
