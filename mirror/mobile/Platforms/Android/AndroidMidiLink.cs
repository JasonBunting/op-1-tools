using Android.Content;
using Android.Media.Midi;
using Android.OS;

namespace Op1Mirror.Mobile;

/// <summary>
/// The OP-1 over Android's MIDI service (android.media.midi). With the OP-1 plugged into the phone (USB OTG), the
/// system lists it as a USB MIDI device; no USB permission prompt is involved.
/// With <see cref="Thru"/> on, every other USB MIDI device (a keyboard, through a hub) is opened too and played into
/// the OP-1 through the same input port (<see cref="MidiThru"/>); one lock keeps messages from interleaving.
/// </summary>
public sealed class AndroidMidiLink : IMidiLink
{
	readonly MidiManager? manager = (MidiManager?)Android.App.Application.Context.GetSystemService(Context.MidiService);
	readonly Handler handler = new(Looper.MainLooper!);
	readonly SysExFramer framer;
	readonly Removal removal;
	MidiDevice? device;
	MidiDeviceInfo? opening;
	DateTime openingSince;
	bool disposed;
	MidiOutputPort? fromOp1;                                  // Android names ports from the device's side
	MidiInputPort? toOp1;
	readonly object sendGate = new();
	readonly Dictionary<int, Keyboard> keyboards = [];          // by MidiDeviceInfo.Id; touched on the main thread only
	readonly HashSet<int> keyboardsOpening = [];
	bool thru;
	volatile bool thruClock;

	public event Action<byte[]>? SysEx;
	public bool Connected => toOp1 is not null && fromOp1 is not null;
	public string Status { get; private set; } = "Looking for the OP-1…";

	public AndroidMidiLink()
	{
		framer = new SysExFramer(m => SysEx?.Invoke(m));
		removal = new Removal(this);
#pragma warning disable CA1422                                // the Executor overload needs API 33; this one covers 26..
		manager?.RegisterDeviceCallback(removal, handler);
#pragma warning restore CA1422
	}

	public void TryConnect()
	{
		if (manager is null) { Status = "This phone has no MIDI support."; return; }
		if (Connected) return;
		if (opening is not null && DateTime.UtcNow - openingSince < TimeSpan.FromSeconds(5)) return;
#pragma warning disable CA1422                                // GetDevices: still works, and covers API 26..32
		var info = manager.GetDevices()?.FirstOrDefault(IsOp1);
#pragma warning restore CA1422
		if (info is null) { Status = "No OP-1 found: plug it in with a USB OTG cable."; return; }
		(opening, openingSince) = (info, DateTime.UtcNow);
		Status = "Opening the OP-1…";
		manager.OpenDevice(info, new Opened(this, info), handler);
	}

	static bool IsOp1(MidiDeviceInfo info) => NamesOp1(info) && info.InputPortCount > 0 && info.OutputPortCount > 0;

	static bool NamesOp1(MidiDeviceInfo info)
	{
		var p = info.Properties;
		string name = $"{p?.GetString(MidiDeviceInfo.PropertyName)} {p?.GetString(MidiDeviceInfo.PropertyProduct)}";
		return name.Contains("OP-1", StringComparison.OrdinalIgnoreCase);
	}

	/// <summary>Any USB MIDI device that sends and isn't the OP-1; the phone's virtual and Bluetooth ones don't count.</summary>
	static bool IsKeyboard(MidiDeviceInfo info) => info.Type == MidiDeviceType.Usb && info.OutputPortCount > 0 && !NamesOp1(info);

	static string NameOf(MidiDeviceInfo info) =>
		info.Properties?.GetString(MidiDeviceInfo.PropertyName) is { Length: > 0 } name ? name : "USB MIDI device";

	void OnOpened(MidiDeviceInfo info, MidiDevice? opened)
	{
		opening = null;
		if (disposed || device is not null) { Quietly(() => opened?.Close()); return; }   // closed or timed out meanwhile
		if (opened is null) { Status = "The OP-1 is busy: close other MIDI apps."; return; }
		device = opened;
		fromOp1 = opened.OpenOutputPort(0);
		toOp1 = opened.OpenInputPort(0);
		if (!Connected) { Close(); Status = "The OP-1 is busy: close other MIDI apps."; return; }
		fromOp1!.Connect(new Receiver(framer));
		Status = $"Connected to \"{info.Properties?.GetString(MidiDeviceInfo.PropertyName)}\".";
	}

	public void Send(byte[] message)
	{
		if (!TrySend(message)) { Close(); Status = "Lost the OP-1; reconnecting…"; }
	}

	/// <summary>Sends whole messages one at a time, from any thread; false when the port has gone.</summary>
	bool TrySend(byte[] message)
	{
		lock (sendGate)
		{
			var to = toOp1;
			if (to is null) return true;
			try { to.Send(message, 0, message.Length); return true; }
			catch (Java.Lang.Exception) { return false; }
		}
	}

	/// <summary>Keyboard messages, on its MIDI thread; a lost OP-1 is noticed by the next <see cref="Send"/>.</summary>
	void Forward(byte[] message) => TrySend(message);

	public bool Thru
	{
		get => thru;
		set
		{
			if (thru == value) return;
			thru = value;
			if (thru) OpenKeyboards();
			else CloseKeyboards();
		}
	}

	public bool ThruClock { get => thruClock; set => thruClock = value; }

	public IReadOnlyList<string> Keyboards => [.. keyboards.Values.Select(k => k.Name)];

	public void Panic()
	{
		foreach (var keyboard in keyboards.Values)
			foreach (var (_, keyboardThru) in keyboard.Ports) keyboardThru.Panic();
		for (int channel = 0; channel < 16; channel++) Forward([(byte)(0xB0 | channel), 123, 0]);   // All Notes Off
	}

	void OpenKeyboards()
	{
		if (manager is null) return;
#pragma warning disable CA1422
		foreach (var info in manager.GetDevices() ?? []) OpenKeyboard(info);
#pragma warning restore CA1422
	}

	void OpenKeyboard(MidiDeviceInfo info)
	{
		if (disposed || !thru || !IsKeyboard(info) || keyboards.ContainsKey(info.Id) || !keyboardsOpening.Add(info.Id)) return;
		manager!.OpenDevice(info, new KeyboardOpened(this, info), handler);
	}

	void OnKeyboardOpened(MidiDeviceInfo info, MidiDevice? opened)
	{
		bool wanted = keyboardsOpening.Remove(info.Id);                // false: unplugged or thru switched off meanwhile
		if (opened is null) return;
		if (disposed || !thru || !wanted || keyboards.ContainsKey(info.Id)) { Quietly(() => opened.Close()); return; }
		var keyboard = new Keyboard(NameOf(info), opened);
		for (int i = 0; i < info.OutputPortCount; i++)
		{
			var port = opened.OpenOutputPort(i);
			if (port is null) continue;                                // another app holds it
			var keyboardThru = new MidiThru(Forward, () => thruClock);
			port.Connect(new KeyboardReceiver(keyboardThru));
			keyboard.Ports.Add((port, keyboardThru));
		}
		if (keyboard.Ports.Count == 0) { Quietly(() => opened.Close()); return; }
		keyboards[info.Id] = keyboard;
	}

	void CloseKeyboard(int id)
	{
		keyboardsOpening.Remove(id);
		if (keyboards.Remove(id, out var keyboard)) keyboard.Close();
	}

	void CloseKeyboards()
	{
		keyboardsOpening.Clear();
		foreach (var keyboard in keyboards.Values) keyboard.Close();
		keyboards.Clear();
	}

	public void Reconnect()
	{
		Close();
		Status = "Reconnecting to the OP-1…";
	}

	void Close()
	{
		var (from, to, dev) = (fromOp1, toOp1, device);
		(fromOp1, toOp1, device) = (null, null, null);
		Quietly(() => from?.Close());                          // these throw when the cable is already gone
		Quietly(() => to?.Close());
		Quietly(() => dev?.Close());
	}

	static void Quietly(Action close)
	{
		try { close(); }
		catch (Java.Lang.Exception) { }
	}

	public void Dispose()
	{
		disposed = true;
		manager?.UnregisterDeviceCallback(removal);
		CloseKeyboards();                                          // their held notes go out first
		Close();
	}

	sealed class Opened(AndroidMidiLink link, MidiDeviceInfo info) : Java.Lang.Object, MidiManager.IOnDeviceOpenedListener
	{
		public void OnDeviceOpened(MidiDevice? device) => link.OnOpened(info, device);
	}

	sealed class KeyboardOpened(AndroidMidiLink link, MidiDeviceInfo info) : Java.Lang.Object, MidiManager.IOnDeviceOpenedListener
	{
		public void OnDeviceOpened(MidiDevice? device) => link.OnKeyboardOpened(info, device);
	}

	/// <summary>An open keyboard: its ports, each with its own thru (a port is one MIDI stream).</summary>
	sealed class Keyboard(string name, MidiDevice device)
	{
		public string Name { get; } = name;
		public List<(MidiOutputPort Port, MidiThru Thru)> Ports { get; } = [];

		/// <summary>Stops listening, then lets go of whatever notes it still held on the OP-1.</summary>
		public void Close()
		{
			foreach (var (port, keyboardThru) in Ports)
			{
				Quietly(() => port.Close());
				keyboardThru.Release();
			}
			Quietly(() => device.Close());
		}
	}

	sealed class KeyboardReceiver(MidiThru keyboardThru) : MidiReceiver
	{
		public override void OnSend(byte[]? msg, int offset, int count, long timestamp)
		{
			if (msg is not null) keyboardThru.Push(msg.AsSpan(offset, count));
		}
	}

	/// <summary>Plug and unplug, for the OP-1 and the keyboards; called on the main thread.</summary>
	sealed class Removal(AndroidMidiLink link) : MidiManager.DeviceCallback
	{
		public override void OnDeviceAdded(MidiDeviceInfo? info)
		{
			if (info is not null) link.OpenKeyboard(info);
		}

		public override void OnDeviceRemoved(MidiDeviceInfo? info)
		{
			if (info is null) return;
			link.CloseKeyboard(info.Id);
			if (link.opening?.Id == info.Id) link.opening = null;
			if (link.device?.Info?.Id != info.Id) return;
			link.Close();
			link.Status = "The OP-1 was unplugged.";
		}
	}

	/// <summary>Called on a MIDI thread with whatever bytes arrived; SysEx comes in pieces.</summary>
	sealed class Receiver(SysExFramer framer) : MidiReceiver
	{
		public override void OnSend(byte[]? msg, int offset, int count, long timestamp)
		{
			if (msg is not null) framer.Push(msg.AsSpan(offset, count));
		}
	}
}
