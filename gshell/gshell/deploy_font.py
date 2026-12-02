#!/usr/bin/env python3
"""
deploy_font.py - Deploy font.ttf to hellox.vhd
Mounts the HelloX VHD and writes font.ttf to the file system root.

Usage: python3 deploy_font.py [vhd_path]

If vhd_path not specified, finds hellox.vhd in standard locations.
"""

import os
import sys
import struct
import subprocess

def find_vhd():
    """Find hellox.vhd in typical locations"""
    candidates = [
        "/home/garryxin/hellox/v190/hellox.vhd",
        "/home/garryxin/hellox/v190/vhd/hellox.vhd",
        "/home/garryxin/hellox/hellox.vhd",
        "/dev/loop0",
    ]
    for c in candidates:
        if os.path.exists(c):
            return c
    # Search for it
    for root, dirs, files in os.walk("/home/garryxin/hellox/"):
        for f in files:
            if f.endswith(".vhd") or f.endswith(".img"):
                return os.path.join(root, f)
    return None

def mount_vhd(vhd_path, mount_point):
    """Mount VHD using losetup + mount"""
    # Find next available loop device
    result = subprocess.run(["losetup", "-f"], capture_output=True, text=True)
    loop_dev = result.stdout.strip()
    if not loop_dev:
        print("ERROR: No available loop device")
        return None
    
    # Set up loop device with offset (for VHD: 512 bytes header)
    result = subprocess.run(
        ["sudo", "losetup", "-o", "32256", loop_dev, vhd_path],
        capture_output=True, text=True
    )
    if result.returncode != 0:
        print(f"ERROR: losetup failed: {result.stderr}")
        return None
    
    # Mount
    os.makedirs(mount_point, exist_ok=True)
    result = subprocess.run(
        ["sudo", "mount", loop_dev, mount_point],
        capture_output=True, text=True
    )
    if result.returncode != 0:
        subprocess.run(["sudo", "losetup", "-d", loop_dev])
        print(f"ERROR: mount failed: {result.stderr}")
        return None
    
    return loop_dev

def unmount_vhd(loop_dev, mount_point):
    """Unmount and detach loop device"""
    subprocess.run(["sudo", "umount", mount_point], check=False)
    if loop_dev:
        subprocess.run(["sudo", "losetup", "-d", loop_dev], check=False)

def main():
    # Find font file
    script_dir = os.path.dirname(os.path.abspath(__file__))
    font_path = os.path.join(script_dir, "font.ttf")
    gshell_path = os.path.join(script_dir, "gshell.exe")
    
    if not os.path.exists(font_path):
        print(f"ERROR: font.ttf not found at {font_path}")
        sys.exit(1)
    if not os.path.exists(gshell_path):
        print(f"ERROR: gshell.exe not found at {gshell_path}")
        sys.exit(1)
    
    # Find VHD
    if len(sys.argv) > 1:
        vhd_path = sys.argv[1]
    else:
        vhd_path = find_vhd()
    
    if not vhd_path:
        print("ERROR: hellox.vhd not found. Specify path as argument.")
        sys.exit(1)
    
    print(f"VHD: {vhd_path}")
    print(f"Font: {font_path} ({os.path.getsize(font_path) / 1024 / 1024:.1f} MB)")
    print(f"gshell: {gshell_path} ({os.path.getsize(gshell_path) / 1024:.0f} KB)")
    
    # Mount VHD
    mount_point = "/tmp/hellox_mount"
    loop_dev = mount_vhd(vhd_path, mount_point)
    if not loop_dev:
        sys.exit(1)
    
    try:
        # Check if mount succeeded
        contents = os.listdir(mount_point)
        print(f"Mounted at {mount_point}: {contents}")
        
        # Copy font.ttf to VHD root
        dest_font = os.path.join(mount_point, "font.ttf")
        dest_gshell = os.path.join(mount_point, "gshell.exe")
        
        subprocess.run(["sudo", "cp", font_path, dest_font], check=True)
        subprocess.run(["sudo", "cp", gshell_path, dest_gshell], check=True)
        subprocess.run(["sudo", "sync"], check=True)
        
        print(f"Copied font.ttf to {dest_font}")
        print(f"Copied gshell.exe to {dest_gshell}")
        print("Deploy complete!")
        
    finally:
        unmount_vhd(loop_dev, mount_point)
        print("Unmounted VHD")

if __name__ == "__main__":
    main()
