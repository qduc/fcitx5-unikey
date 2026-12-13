"""Inject physical key names into the isolated QEMU guest, never the host."""

import os
from pathlib import Path
import re
import socket
import sys
import time

lab = Path(os.environ.get('XDG_CACHE_HOME', Path.home() / '.cache')) / 'unikey-desktop-lab'
with socket.socket(socket.AF_UNIX) as monitor:
    monitor.connect(str(lab / 'monitor.sock'))
    for key in sys.argv[1:]:
        if not re.fullmatch('[a-z0-9_-]+', key):
            sys.exit(f'Invalid key: {key}')
        monitor.sendall(f'sendkey {key} 45\n'.encode())
        time.sleep(0.15)  # Pace hardware keypresses so modifiers are released.
