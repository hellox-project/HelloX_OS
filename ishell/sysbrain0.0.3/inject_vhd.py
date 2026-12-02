"""
Inject a file into HelloX VHD's FAT32 partition.
Usage: python3 inject_vhd.py <vhd_path> <source_file> <dest_name_8x3>
Example: python3 inject_vhd.py hellox.vhd smtp_mini.exe SMTPMINI.EXE
"""
import struct
import sys
import os

SECTOR_SIZE = 512

def inject_file(vhd_path, source_path, dest_name_83, output_path=None):
    """Inject a file into FAT32 partition of a VHD."""
    
    with open(vhd_path, "rb") as f:
        vhd = bytearray(f.read())
    
    # Parse MBR - first partition
    for i in range(4):
        off = 0x1BE + i * 16
        entry = vhd[off:off+16]
        part_type = entry[4]
        lba_start = struct.unpack_from("<I", entry, 8)[0]
        sector_count = struct.unpack_from("<I", entry, 12)[0]
        if part_type != 0 and lba_start > 0:
            break
    else:
        print("No partition found!")
        return False
    
    print(f"Partition: type={part_type:02X}, start={lba_start}, sectors={sector_count}")
    
    # Read BPB
    bpb = vhd[lba_start * SECTOR_SIZE : (lba_start + 1) * SECTOR_SIZE]
    bytes_per_sector = struct.unpack_from("<H", bpb, 0x0B)[0]
    sectors_per_cluster = bpb[0x0D]
    reserved_sectors = struct.unpack_from("<H", bpb, 0x0E)[0]
    fat_count = bpb[0x10]
    sectors_per_fat = struct.unpack_from("<I", bpb, 0x24)[0]
    root_cluster = struct.unpack_from("<I", bpb, 0x2C)[0]
    volume_id = struct.unpack_from("<I", bpb, 0x27)[0]
    
    fat1_start = (lba_start + reserved_sectors) * SECTOR_SIZE
    fat2_start = fat1_start + sectors_per_fat * SECTOR_SIZE
    data_start = fat2_start + sectors_per_fat * SECTOR_SIZE  # After FAT2
    # Actually data starts after all FATs:
    data_start = (lba_start + reserved_sectors + fat_count * sectors_per_fat) * SECTOR_SIZE
    cluster_size = sectors_per_cluster * bytes_per_sector
    
    print(f"FAT: {fat_count} copies, {sectors_per_fat} sectors each")
    print(f"Cluster: {cluster_size} bytes ({sectors_per_cluster} sectors)")
    print(f"Data start: {data_start}")
    
    # Read source file
    with open(source_path, "rb") as f:
        file_data = f.read()
    file_size = len(file_data)
    clusters_needed = (file_size + cluster_size - 1) // cluster_size
    
    # Pad dest name to 8.3 format
    name_parts = dest_name_83.split('.')
    name_8 = name_parts[0].upper().ljust(8)[:8]
    ext_3 = (name_parts[1].upper() if len(name_parts) > 1 else "   ").ljust(3)[:3]
    dest_83 = (name_8 + ext_3).encode('ascii')
    
    print(f"Source: {os.path.basename(source_path)} ({file_size} bytes)")
    print(f"Dest: {dest_83.decode()} ({clusters_needed} clusters needed)")
    
    # Scan root directory for an entry to replace
    root_start = data_start + (root_cluster - 2) * cluster_size
    replaced = False
    
    # Find first entry with 0xE5 (deleted) or 0x00 (free), or overwrite EXMMAPP EXE
    target_name = b"EXAMAPP EXE"  # overwrite this test file
    
    for entry_idx in range(256):  # scan up to 256 dir entries
        entry_off = root_start + entry_idx * 32
        if entry_off + 32 > len(vhd):
            break
        entry_name = vhd[entry_off:entry_off+11]
        first = vhd[entry_off]
        attr = vhd[entry_off + 11]
        
        if first == 0:
            # Free slot
            print(f"Free slot at dir entry {entry_idx}")
            break
        if first == 0xE5:
            print(f"Deleted slot at dir entry {entry_idx}")
            continue
        if attr == 0x0F:  # LFN
            continue
        
        # Check if this matches our target
        if entry_name == target_name:
            print(f"Replacing entry {entry_idx}: '{entry_name.decode()}'")
            # Free the old cluster chain
            old_cl_lo = struct.unpack_from("<H", vhd, entry_off+26)[0]
            old_cl_hi = struct.unpack_from("<H", vhd, entry_off+20)[0]
            old_first_cluster = (old_cl_hi << 16) | old_cl_lo
            print(f"  Old first cluster: {old_first_cluster}")
            
            # Free old chain (mark all as 0)
            cl = old_first_cluster
            while cl >= 2 and cl < 0x0FFFFFF8:
                fat_off = fat1_start + cl * 4
                next_val = struct.unpack_from("<I", vhd, fat_off)[0] & 0x0FFFFFFF
                # Mark as free
                struct.pack_into("<I", vhd, fat_off, 0)
                struct.pack_into("<I", vhd, fat2_start + (fat_off - fat1_start), 0)
                if next_val >= 0x0FFFFFF8:
                    break
                cl = next_val
            
            replaced = True
            break
    
    # Find free clusters in FAT
    free_clusters = []
    max_clusters = (len(vhd) - data_start) // cluster_size
    for cluster in range(2, max_clusters + 2):
        fat_off = fat1_start + cluster * 4
        if fat_off + 4 > len(vhd):
            break
        val = struct.unpack_from("<I", vhd, fat_off)[0] & 0x0FFFFFFF
        if val == 0:
            free_clusters.append(cluster)
            if len(free_clusters) >= clusters_needed:
                break
    
    print(f"Free clusters found: {len(free_clusters)} (need {clusters_needed})")
    
    if len(free_clusters) < clusters_needed:
        print("ERROR: Not enough free clusters!")
        return False
    
    alloc = free_clusters[:clusters_needed]
    print(f"Allocating clusters: {alloc[0]}..{alloc[-1]}")
    
    # Write cluster chain to FAT
    for i, cl in enumerate(alloc):
        fat_off = fat1_start + cl * 4
        if i < len(alloc) - 1:
            next_val = alloc[i + 1]
        else:
            next_val = 0x0FFFFFFF  # End of chain
        
        struct.pack_into("<I", vhd, fat_off, next_val)
        # Mirror to FAT2
        struct.pack_into("<I", vhd, fat2_start + (fat_off - fat1_start), next_val)
    
    # Write file data to clusters
    file_offset = 0
    for cl in alloc:
        cl_start = data_start + (cl - 2) * cluster_size
        write_size = min(cluster_size, file_size - file_offset)
        vhd[cl_start:cl_start + write_size] = file_data[file_offset:file_offset + write_size]
        file_offset += write_size
    
    print(f"File data written: {file_offset} bytes")
    
    # Update directory entry
    if replaced:
        # Find the target entry again
        for entry_idx in range(256):
            entry_off = root_start + entry_idx * 32
            entry_name = vhd[entry_off:entry_off+11]
            if entry_name == target_name:
                # Update cluster and size
                first_cluster = alloc[0]
                struct.pack_into("<H", vhd, entry_off+20, (first_cluster >> 16) & 0xFFFF)
                struct.pack_into("<H", vhd, entry_off+26, first_cluster & 0xFFFF)
                struct.pack_into("<I", vhd, entry_off+28, file_size)
                # Also rename
                vhd[entry_off:entry_off+11] = dest_83
                print(f"  Dir entry updated: cluster={first_cluster} size={file_size}")
                break
    else:
        # Find first free slot
        for entry_idx in range(256):
            entry_off = root_start + entry_idx * 32
            first = vhd[entry_off]
            if first == 0 or first == 0xE5:
                # Write new entry
                vhd[entry_off:entry_off+11] = dest_83
                vhd[entry_off+11] = 0x20  # archive
                vhd[entry_off+12] = 0
                vhd[entry_off+13] = 0
                struct.pack_into("<H", vhd, entry_off+14, 0)  # create time
                struct.pack_into("<H", vhd, entry_off+16, 0)  # create date
                struct.pack_into("<H", vhd, entry_off+18, 0)  # access date
                first_cluster = alloc[0]
                struct.pack_into("<H", vhd, entry_off+20, (first_cluster >> 16) & 0xFFFF)
                struct.pack_into("<H", vhd, entry_off+22, 0)  # mod time
                struct.pack_into("<H", vhd, entry_off+24, 0)  # mod date
                struct.pack_into("<H", vhd, entry_off+26, first_cluster & 0xFFFF)
                struct.pack_into("<I", vhd, entry_off+28, file_size)
                print(f"  New dir entry [{entry_idx}]: cluster={first_cluster} size={file_size}")
                break
    
    # Write output
    if output_path:
        with open(output_path, "wb") as f:
            f.write(vhd)
        print(f"Written to {output_path}")
    
    return True


if __name__ == "__main__":
    if len(sys.argv) < 3:
        print(f"Usage: {sys.argv[0]} <vhd_path> <source_file> [dest_name] [output_vhd]")
        sys.exit(1)
    
    vhd_path = sys.argv[1]
    source_path = sys.argv[2]
    dest_name = sys.argv[3] if len(sys.argv) > 3 else "SMTPMINI.EXE"
    output_path = sys.argv[4] if len(sys.argv) > 4 else vhd_path
    
    inject_file(vhd_path, source_path, dest_name, output_path)
