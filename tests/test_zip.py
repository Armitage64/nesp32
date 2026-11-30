"""The firmware's zips (zip.c): raw deflate unpacked, held to Python's zlib,
and a zip's entries found and unpacked, held to its zipfile.

The inflater is the firmware's own, not the ESP32's ROM's, so that this
runs the code a nesp32 does. Damaged data must never make it read or write
past what it was given: it says it could not, and that is all.
"""

import io
import random
import struct
import zipfile
import zlib

import nesp
import pytest


def deflate(data, level=6, strategy=zlib.Z_DEFAULT_STRATEGY, memlevel=8):
    packer = zlib.compressobj(level, zlib.DEFLATED, -15, memlevel, strategy)
    return packer.compress(data) + packer.flush()


def sample(rng, size):
    """Data like an NSF's: runs, repeats and noise."""
    out = bytearray()
    while len(out) < size:
        kind = rng.random()
        if kind < 0.3:
            out += bytes([rng.randrange(256)]) * rng.randrange(1, 300)
        elif kind < 0.6 and out:
            start = rng.randrange(len(out))
            out += out[start:start + rng.randrange(1, 260)]
        else:
            out += bytes(rng.randrange(256) for _ in range(rng.randrange(1, 64)))
    return bytes(out[:size])


# --- deflate --------------------------------------------------------------------------

@pytest.mark.parametrize("level", [0, 1, 6, 9])
@pytest.mark.parametrize("strategy", [zlib.Z_DEFAULT_STRATEGY, zlib.Z_FIXED, zlib.Z_HUFFMAN_ONLY,
                                      zlib.Z_RLE, zlib.Z_FILTERED])
def test_what_zlib_deflates_comes_out_as_it_went_in(level, strategy):
    rng = random.Random(level * 10 + strategy)
    for size in (0, 1, 2, 100, 5000, 70000):
        data = sample(rng, size)
        assert nesp.inflate(deflate(data, level, strategy), room=size + 1) == data


@pytest.mark.parametrize("seed", range(60))
def test_data_made_at_random_comes_out_as_it_went_in(seed):
    rng = random.Random(seed)
    data = sample(rng, rng.randrange(0, 40000))
    packed = deflate(data, rng.randrange(0, 10), rng.choice([0, 1, 2, 3, 4]), rng.randrange(1, 10))
    assert nesp.inflate(packed, room=len(data) + rng.randrange(0, 10)) == data


def test_noise_that_does_not_shrink_is_stored_and_still_comes_out():
    data = bytes(random.Random(1).randrange(256) for _ in range(100000))     # several blocks
    assert nesp.inflate(deflate(data, 9), room=len(data)) == data


def test_what_will_not_fit_is_refused():
    data = sample(random.Random(2), 3000)
    assert nesp.inflate(deflate(data), room=2999) is None
    assert nesp.inflate(deflate(data, 0), room=2999) is None


@pytest.mark.parametrize("seed", range(200))
def test_damaged_data_is_refused_or_unpacked_never_overrun(seed):
    rng = random.Random(seed)
    data = sample(rng, rng.randrange(1, 5000))
    packed = bytearray(deflate(data, rng.randrange(0, 10)))
    for _ in range(rng.randrange(1, 4)):
        packed[rng.randrange(len(packed))] ^= 1 << rng.randrange(8)
    if rng.random() < 0.3:
        packed = packed[:rng.randrange(len(packed))]
    made = nesp.inflate(bytes(packed), room=len(data))
    assert made is None or len(made) <= len(data)
    try:
        want = zlib.decompress(bytes(packed), -15)
    except zlib.error:
        want = None
    if made is not None and want is not None:
        assert made == want


def test_noise_is_not_deflate():
    rng = random.Random(3)
    refused = sum(nesp.inflate(bytes(rng.randrange(256) for _ in range(200)), room=4096) is None
                  for _ in range(100))
    assert refused > 50


# --- a zip ----------------------------------------------------------------------------

def zip_of(files, comment=b"", method=zipfile.ZIP_DEFLATED):
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w", method) as archive:
        for name, data in files:
            archive.writestr(name, data)
        archive.comment = comment
    return out.getvalue()


def test_a_zips_entries_are_found_and_unpacked():
    rng = random.Random(4)
    files = [("Game (1990)(Maker).nsf", sample(rng, 16000)), ("Game (1990)(Maker).m3u",
             b"x.nsf::NSF,1,Title,1:00,,\n" * 5), ("empty.txt", b""), ("art.png", sample(rng, 900))]
    data = zip_of(files)
    entries = nesp.zip_entries(data)
    assert [entry[0].decode() for entry in entries] == [name for name, _ in files]
    assert all(entry[4] for entry in entries)
    for index, (name, content) in enumerate(files):
        assert entries[index][3] == len(content)
        assert nesp.zip_unpack(data, index) == content


def test_a_zip_stored_or_with_a_comment_is_read_too():
    files = [("a.nsf", b"NESM\x1a" + bytes(200)), ("b.m3u", b"text")]
    stored = zip_of(files, method=zipfile.ZIP_STORED)
    assert [entry[1] for entry in nesp.zip_entries(stored)] == [0, 0]
    assert nesp.zip_unpack(stored, 0) == files[0][1]
    commented = zip_of(files, comment=b"Ripped by someone" * 100)
    assert nesp.zip_unpack(commented, 1) == b"text"


def test_a_zips_own_zip_from_zophars_is_read_as_zipfile_reads_it():
    # Zophar's zips are written by something else than Python's zipfile:
    # some entries stored, some deflated, as the one for Dr. Mario is.
    rng = random.Random(5)
    out = io.BytesIO()
    with zipfile.ZipFile(out, "w") as archive:
        archive.writestr(zipfile.ZipInfo("tune.nsf"), sample(rng, 9000), zipfile.ZIP_STORED)
        archive.writestr(zipfile.ZipInfo("tune.m3u"), b"m" * 300, zipfile.ZIP_DEFLATED)
    data = out.getvalue()
    with zipfile.ZipFile(io.BytesIO(data)) as archive:
        for index, info in enumerate(archive.infolist()):
            assert nesp.zip_unpack(data, index) == archive.read(info)


def test_what_is_not_a_zip_has_no_entries():
    assert nesp.zip_entries(b"") == []
    assert nesp.zip_entries(b"PK\x05\x06") == []
    assert nesp.zip_entries(bytes(random.Random(6).randrange(256) for _ in range(5000))) == []


@pytest.mark.parametrize("seed", range(150))
def test_a_damaged_zip_is_read_as_far_as_it_can_be_never_past_its_end(seed):
    rng = random.Random(seed)
    files = [("t%d.nsf" % index, sample(rng, rng.randrange(0, 3000))) for index in range(3)]
    data = bytearray(zip_of(files))
    for _ in range(rng.randrange(1, 6)):
        data[rng.randrange(len(data))] = rng.randrange(256)
    if rng.random() < 0.3:
        data = data[:rng.randrange(len(data))]
    for index, (name, method, packed, size, found) in enumerate(nesp.zip_entries(bytes(data))):
        made = nesp.zip_unpack(bytes(data), index, room=max(size, 1))
        assert made is None or len(made) == size
