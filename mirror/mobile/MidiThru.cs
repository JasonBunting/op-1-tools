namespace Op1Mirror.Mobile;

/// <summary>
/// MIDI thru for one keyboard port: turns its raw byte stream (split anywhere, running status allowed) into complete
/// messages for the OP-1, minus what must not reach it:
///   1. SysEx, active sensing, reset, MIDI time code, song select and tune request: always dropped.
///   2. Clock, start, continue, stop and song position: only while <see cref="Clock"/> is on.
///   3. Control changes 118–122 on channel 16: Mirror's own settings (mirror/plugin/mirror.c), so a keyboard can't
///      change them.
/// Everything else goes through unchanged. Held notes are tracked so they can be released when the keyboard goes.
/// <see cref="Push"/> runs on the port's MIDI thread, the rest on others: a lock covers the state.
/// </summary>
public sealed class MidiThru(Action<byte[]> forward, Func<bool> clock)
{
	readonly object gate = new();
	readonly bool[] held = new bool[16 * 128];
	readonly byte[] data = new byte[2];
	int status, count, usedChannels;                              // status 0: no running status, data bytes ignored
	bool inSysEx;

	public const int ControlChannel = 15, FirstControlCc = 118, LastControlCc = 122;

	public bool Clock => clock();

	public void Push(ReadOnlySpan<byte> bytes)
	{
		lock (gate)
			foreach (var b in bytes) Take(b);
	}

	void Take(byte b)
	{
		if (b >= 0xF8)                                            // real-time: may sit anywhere, even inside SysEx
		{
			if (b is 0xF8 or 0xFA or 0xFB or 0xFC && Clock) forward([b]);
			return;
		}
		if (b == 0xF0) { (inSysEx, status) = (true, 0); return; }
		if (b == 0xF7) { inSysEx = false; return; }
		if (b >= 0x80)
		{
			inSysEx = false;
			status = b is 0xF4 or 0xF5 or 0xF6 ? 0 : b;           // undefined, and tune request (no data): drop
			count = 0;
			return;
		}
		if (inSysEx || status == 0) return;
		data[count++] = b;
		if (count < Length(status)) return;
		count = 0;
		Emit();
		if (status >= 0xF0) status = 0;                           // system common has no running status
	}

	static int Length(int status) => status switch
	{
		>= 0xC0 and < 0xE0 => 1,                                  // program change, channel pressure
		0xF1 or 0xF3 => 1,                                        // time code quarter frame, song select
		_ => 2,
	};

	void Emit()
	{
		if (status >= 0xF0)
		{
			if (status == 0xF2 && Clock) forward([0xF2, data[0], data[1]]);
			return;
		}
		int kind = status & 0xF0, channel = status & 0x0F;
		if (kind == 0xB0 && channel == ControlChannel && data[0] is >= FirstControlCc and <= LastControlCc) return;
		if (kind == 0x90 && data[1] > 0) held[channel * 128 + data[0]] = true;
		else if (kind is 0x80 or 0x90) held[channel * 128 + data[0]] = false;
		usedChannels |= 1 << channel;
		forward(Length(status) == 1 ? [(byte)status, data[0]] : [(byte)status, data[0], data[1]]);
	}

	/// <summary>The keyboard went: note-offs for whatever it still holds.</summary>
	public void Release()
	{
		lock (gate)
		{
			for (int i = 0; i < held.Length; i++)
				if (held[i]) forward([(byte)(0x80 | i / 128), (byte)(i % 128), 0]);
			Array.Clear(held);
			(status, count, inSysEx) = (0, 0, false);
		}
	}

	/// <summary>Every note off on every channel this keyboard has played on, then All Notes Off (CC 123) there.</summary>
	public void Panic()
	{
		lock (gate)
		{
			for (int channel = 0; channel < 16; channel++)
			{
				if ((usedChannels & 1 << channel) == 0) continue;
				for (int note = 0; note < 128; note++) forward([(byte)(0x80 | channel), (byte)note, 0]);
				forward([(byte)(0xB0 | channel), 123, 0]);
			}
			Array.Clear(held);
		}
	}
}
