#!/usr/bin/env python3
"""Off-board rescue over an EXISTING trusted SSH route. Not an automatic watchdog."""
import argparse
import re
import shlex
import subprocess

CHECK = '''set -eu
test -d /fs/sda0/opt/hmi/ID5/data/ro/Plugins
if test -f /fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest; then
  echo 'Manager manifest present'
else
  echo 'Manager manifest absent'
fi
echo 'SSH command execution on hu-omap works NOW; this does not test survival of an HMI crash'
'''
DISABLE = '''set -eu
src=/fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager/NpmManager.manifest
dst=/fs/sda0/opt/nbtpm/quarantine/NpmManager.manifest
for path in /fs /fs/sda0 /fs/sda0/opt /fs/sda0/opt/hmi /fs/sda0/opt/hmi/ID5 /fs/sda0/opt/hmi/ID5/data /fs/sda0/opt/hmi/ID5/data/ro /fs/sda0/opt/hmi/ID5/data/ro/Plugins /fs/sda0/opt/hmi/ID5/data/ro/Plugins/NpmManager /fs/sda0/opt/nbtpm /fs/sda0/opt/nbtpm/quarantine /var /var/opt /var/opt/nbtpm /var/opt/nbtpm/hmi-disabled; do
  test ! -L "$path"
done
mkdir -p /var/opt/nbtpm
umask 077
echo disabled > /var/opt/nbtpm/hmi-disabled
sync
if test ! -f "$src"; then echo 'Manifest already absent; startup gate disabled'; exit 0; fi
test ! -L "$src"
test ! -L /fs/sda0/opt/nbtpm
test ! -L /fs/sda0/opt/nbtpm/quarantine
test ! -e "$dst"
trap 'mount -o remount ro /fs/sda0' 0
mount -o remount rw /fs/sda0
mkdir -p /fs/sda0/opt/nbtpm/quarantine
mv "$src" "$dst"
sync
echo 'Only NpmManager manifest quarantined; no reboot attempted'
'''

def command(host, port, disable=False, legacy=False):
    if not re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9.-]{0,252}", host) or not 1 <= port <= 65535:
        raise ValueError("Invalid host or port")
    args = ["ssh", "-p", str(port), "-o", "ConnectTimeout=5", "-o", "StrictHostKeyChecking=yes"]
    if legacy:
        args += ["-o", "HostKeyAlgorithms=+ssh-dss", "-m", "hmac-sha1"]
    script = DISABLE if disable else CHECK
    args += ["root@" + host, "on -f /net/hu-omap/ /bin/sh -c " + shlex.quote(script)]
    return args

if __name__ == "__main__":
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--host", required=True)
    p.add_argument("--port", type=int, default=22)
    p.add_argument("--legacy", action="store_true", help="Opt in to the old HU SSH algorithms")
    mode = p.add_mutually_exclusive_group(required=True)
    mode.add_argument("--check", action="store_true", help="Read-only connectivity check")
    mode.add_argument("--disable-manager", action="store_true", help="Write startup kill flag and move ONLY manager manifest out of loader path")
    p.add_argument("--print-command", action="store_true", help="Show command without connecting")
    a = p.parse_args()
    cmd = command(a.host, a.port, a.disable_manager, a.legacy)
    if a.print_command:
        print(shlex.join(cmd))
    else:
        # Password entry (if needed) belongs to the SSH client, never to this script.
        try:
            raise SystemExit(subprocess.run(cmd, timeout=60).returncode)
        except subprocess.TimeoutExpired:
            p.exit(1, "SSH timed out. Remote action may be incomplete; inspect before retrying.\n")
