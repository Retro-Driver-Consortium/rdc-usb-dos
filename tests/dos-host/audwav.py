"""Read PCM WAV captures and measure the loudest second of audio."""

import io
import math
import struct
import wave


def dominant(samples, rate):
    """Hann-windowed FFT, with interpolation between frequency bins."""
    size = 1 << (len(samples) - 1).bit_length()
    mean = sum(samples) / len(samples)
    values = [(sample - mean) * (0.5 - 0.5 * math.cos(math.tau * i / len(samples)))
              for i, sample in enumerate(samples)]
    values.extend([0j] * (size - len(values)))
    j = 0
    for i in range(1, size):
        bit = size >> 1
        while j & bit:
            j ^= bit
            bit >>= 1
        j ^= bit
        if i < j:
            values[i], values[j] = values[j], values[i]

    width = 2
    while width <= size:
        half = width // 2
        weights = [complex(math.cos(math.tau * k / width), -math.sin(math.tau * k / width))
                   for k in range(half)]
        for start in range(0, size, width):
            for k, weight in enumerate(weights):
                even = values[start + k]
                odd = values[start + k + half] * weight
                values[start + k] = even + odd
                values[start + k + half] = even - odd
        width *= 2

    power = [abs(value) ** 2 for value in values[:size // 2 + 1]]
    i = max(range(1, len(power)), key=power.__getitem__)
    if power[i] == 0:
        return None
    offset = 0.0
    if i + 1 < len(power):
        left, center, right = (math.log(max(p, 1e-300)) for p in power[i - 1:i + 2])
        if left + right != 2 * center:
            offset = 0.5 * (left - right) / (left + right - 2 * center)
    return (i + offset) * rate / size


def _finalised(source):
    """A WAV whose writer was ended before it could fill the header in (QEMU's wav
    backend leaves both sizes 0 until a clean exit): the sizes are taken from the
    file's length."""
    if hasattr(source, "read"):
        data = source.read()
    else:
        with open(source, "rb") as f:
            data = f.read()
    if len(data) >= 44 and data[:4] == b"RIFF" and data[8:12] == b"WAVE":
        pos = 12
        while pos + 8 <= len(data):
            tag = data[pos:pos + 4]
            size = int.from_bytes(data[pos + 4:pos + 8], "little")
            if tag == b"data":
                have = len(data) - (pos + 8)
                if size == 0 or size > have:
                    data = (data[:4] + (len(data) - 8).to_bytes(4, "little") + data[8:pos + 4]
                            + have.to_bytes(4, "little") + data[pos + 8:])
                break
            pos += 8 + size + (size & 1)
    return io.BytesIO(data)


def analyse(source, start=0, end=None, threshold=0.005):
    """Measure a WAV (path or stream), optionally restricted to a time interval.

    Non-silence is the total duration of 10 ms blocks above the peak threshold
    (a fraction of full scale). The loudest window is chosen by energy on the
    strongest channel, so stereo antiphase does not hide a tone.
    """
    source = _finalised(source)
    with wave.open(source, "rb") as wav:
        rate, channels, width = wav.getframerate(), wav.getnchannels(), wav.getsampwidth()
        frames = wav.getnframes()
        first = min(frames, max(0, round(start * rate)))
        last = frames if end is None else min(frames, max(first, round(end * rate)))
        wav.setpos(first)
        raw = wav.readframes(last - first)
    if len(raw) != (last - first) * width * channels:
        raise ValueError("truncated WAV data")
    if width == 1:
        pcm = [value - 128 for value in raw]
    elif width == 3:
        pcm = [int.from_bytes(raw[i:i + 3], "little", signed=True) for i in range(0, len(raw), 3)]
    else:
        pcm = [value[0] for value in struct.iter_unpack({2: "<h", 4: "<i"}[width], raw)]
    scale = 1 << (8 * width - 1)
    samples = [pcm[channel::channels] for channel in range(channels)]
    length = last - first
    block = max(1, rate // 100)
    active = sum(min(block, length - i) for i in range(0, length, block)
                 if any(max(map(abs, ch[i:i + block])) >= scale * threshold for ch in samples))

    best_energy, best_start, best_channel = 0, 0, 0
    span = min(rate, length)
    for channel, ch in enumerate(samples):
        energy = sum(value * value for value in ch[:span])
        for i in range(length - span + 1):
            if energy > best_energy:
                best_energy, best_start, best_channel = energy, i, channel
            if i + span < length:
                energy += ch[i + span] ** 2 - ch[i] ** 2
    frequency = None
    if active and span >= 4:
        frequency = dominant(samples[best_channel][best_start:best_start + span], rate)
    peak = max(map(abs, pcm), default=0) / scale
    return dict(frequency_hz=frequency, peak=peak,
                peak_dbfs=20 * math.log10(peak) if peak else None,
                non_silent_seconds=active / rate, sample_rate=rate, seconds=length / rate,
                window_start=(first + best_start) / rate)


def has_tone(reading, frequency, tolerance=5.0):
    """True when the dominant audible frequency is within tolerance (Hz)."""
    measured = reading["frequency_hz"]
    return measured is not None and abs(measured - frequency) <= tolerance


def write_tone(destination, frequency, rate, seconds, silence=0):
    count = round(seconds * rate)
    tone = b"".join(struct.pack("<h", round(12000 * math.sin(math.tau * frequency * i / rate)))
                    for i in range(count))
    quiet = bytes(2 * round(silence * rate))
    with wave.open(destination, "wb") as wav:
        wav.setparams((1, 2, rate, 0, "NONE", "not compressed"))
        wav.writeframes(quiet + tone + quiet)


def self_test():
    # In-memory WAVs keep the self-test independent of temporary file paths.
    from io import BytesIO

    wav = BytesIO()
    write_tone(wav, 440.4, 8000, 1.3, silence=0.4)
    wav.seek(0)
    tone = analyse(wav)
    assert has_tone(tone, 440.4, 0.2) and not has_tone(tone, 697)
    assert abs(tone["non_silent_seconds"] - 1.3) < 0.02
    assert abs(tone["peak"] - 12000 / 32768) < 0.001
    wav.seek(0)
    silence = analyse(wav, end=0.3)
    assert not has_tone(silence, 440) and silence["non_silent_seconds"] == silence["peak"] == 0

    wav.seek(0)
    wav.truncate()
    write_tone(wav, 697, 11025, 0.5)
    wav.seek(0)
    assert has_tone(analyse(wav), 697)
    print("audwav self-test passed")


if __name__ == "__main__":
    self_test()
