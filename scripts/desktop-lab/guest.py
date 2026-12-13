"""Run one command on the private serial console of the disposable live guest."""

import base64
import os
from pathlib import Path
import re
import socket
import sys
import uuid

lab = Path(os.environ.get('XDG_CACHE_HOME', Path.home() / '.cache')) / 'unikey-desktop-lab'
command = base64.b64encode(sys.stdin.buffer.read())
if len(command) > 3800:
    sys.exit('Command too long for one serial line; split it into smaller commands.')
marker = uuid.uuid4().hex.encode()
with socket.socket(socket.AF_UNIX) as console:
    console.connect(str(lab / 'serial.sock'))
    console.settimeout(5)
    console.sendall(b'\rPS1=; bind "set enable-bracketed-paste off"; stty -echo; echo; echo BEGIN' + marker + b'\r')
    stream = console.makefile('rb')
    for line in stream:
        if line.strip() == b'BEGIN' + marker:
            break
    else:
        sys.exit('No guest shell')
    console.settimeout(420)
    console.sendall(b'echo ' + command + b' | base64 -d | bash; echo END' + marker + b':$?; stty echo\r')
    for line in stream:
        result = re.search(b'END' + marker + b':([0-9]+)', line)
        if result:
            sys.exit(int(result[1]))
        sys.stdout.buffer.write(line.replace(b'\r', b''))
    sys.exit('Guest disconnected')
