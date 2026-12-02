#!/usr/bin/env bash
# Called on disposable CI runners. A usable character device is not sufficient:
# verify the actual KVM API and creation of a VM under the emulator's user.
set -euo pipefail
mkdir -p kvm-evidence
{
  uname -a
  lscpu
  id
  lsmod | grep kvm || true
  sudo modprobe kvm || true
  if grep -qm1 GenuineIntel /proc/cpuinfo; then
    sudo modprobe kvm_intel || true
  elif grep -qm1 AuthenticAMD /proc/cpuinfo; then
    sudo modprobe kvm_amd || true
  fi
  sudo udevadm trigger --name-match=kvm || true
  sudo udevadm settle --timeout=15 || true
  if [ -r /sys/class/misc/kvm/dev ] && [ ! -e /dev/kvm ]; then
    IFS=: read -r major minor < /sys/class/misc/kvm/dev
    sudo mknod /dev/kvm c "$major" "$minor"
  fi
  ls -l /dev/kvm || true
  sudo dmesg | grep -iE 'kvm|virtualization' | tail -40 || true
  test -c /dev/kvm || { echo "KVM device unavailable"; exit 1; }
  if [ ! -r /dev/kvm ] || [ ! -w /dev/kvm ]; then
    sudo chown "$(id -u):$(id -g)" /dev/kvm
    sudo chmod 0600 /dev/kvm
  fi
  python3 - <<'PY'
import os, fcntl
fd=os.open("/dev/kvm",os.O_RDWR)
try:
    if fcntl.ioctl(fd,0xAE00,0)!=12:
        raise RuntimeError("Unexpected KVM API version")
    vm=fcntl.ioctl(fd,0xAE01,0)
    os.close(vm)
    print("PASS KVM: real VM creation")
finally:
    os.close(fd)
PY
} 2>&1 | tee kvm-evidence/host.txt
