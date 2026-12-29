"""The ROMs this port supports. `python3 roms.py file` prints a ROM's version, CRC32 and size, or why it can't be used."""
import sys
import zlib

SUPPORTED = {
    0x9438F5DD: {
        "id": "nhl94",
        "name": "NHL Hockey '94",
        "detail": "The original cartridge, USA and Europe",
        "size": 1048576,
    },
    0xA9A06B92: {
        "id": "nhl26",
        "name": "NHL 2026 - 94 Edition v5.1W",
        "detail": "Community ROM hack with current NHL teams and rosters",
        "size": 3145728,
    },
}


def identify(path):
    """(version, message). The version is None if the file can't be used."""
    try:
        with open(path, "rb") as f:
            data = f.read(0x800000)
    except OSError as e:
        return None, f"That file can't be opened: {e.strerror}."
    known = SUPPORTED.get(zlib.crc32(data))
    if known:
        return known, known["name"]
    if data[:2] in (b"MZ", b"PK"):
        return None, "This is a zip file or a program, not a ROM. Unzip it first, then pick the .bin or .md file."
    if data[0x100:0x104] != b"SEGA":
        return None, "This isn't a Sega Genesis ROM. If it's an .smd file, convert it to .bin first."
    title = " ".join(data[0x150:0x180].decode("ascii", "replace").split())
    if "NHL" in title.upper() or "HOCKEY" in title.upper():
        return None, f"This is a hockey ROM ({title}), but not a version that's supported yet."
    return None, f"This is a different game ({title})."


if __name__ == "__main__":
    version, message = identify(sys.argv[1])
    if not version:
        print(message)
        sys.exit(1)
    crc = next(c for c, v in SUPPORTED.items() if v is version)
    print(version["id"], f"{crc:08X}", version["size"])
