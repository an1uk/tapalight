using System.ComponentModel;
using System.Runtime.InteropServices;
using Microsoft.Win32.SafeHandles;
using Tapalight.Core;

namespace Tapalight;

/// <summary>The KB1's vendor HID collection. Sends only the packets <see cref="Packets"/> can build.</summary>
internal sealed unsafe partial class HidPort : ILedPort
{
    private const ushort Vid = 0x8089, Pid = 0x0008, UsagePage = 0xFF11, Usage = 0x0002;
    private const ushort Model = 0x0058, Firmware = 0x0903;
    private const int TimeoutMs = 1000, IoPending = 997;

    private readonly SafeFileHandle _handle;
    private readonly ManualResetEvent _done = new(false);

    private HidPort(SafeFileHandle handle) => _handle = handle;

    public static HidPort Open()
    {
        var paths = Find();
        if (paths.Count != 1)
            throw new IOException(paths.Count == 0 ? "No FiiO KB1 found." : "More than one FiiO KB1 found.");
        var handle = CreateFile(paths[0], 0xC0000000, 3, 0, 3, 0x40000000, 0); // read/write, overlapped
        if (handle.IsInvalid) throw new IOException("The keypad could not be opened.", new Win32Exception());
        var port = new HidPort(handle);
        try
        {
            var info = port.Request(Packets.ReadInfo(), Packets.Info, 0);
            if (info.Length < 4 || BitConverter.ToUInt16(info, 0) != Model || BitConverter.ToUInt16(info, 2) != Firmware)
                throw new InvalidOperationException("This keypad model or firmware has not been tested, so Tapalight leaves it alone.");
            return port;
        }
        catch
        {
            port.Dispose();
            throw;
        }
    }

    public byte[] Read(int index)
    {
        var data = Request(Packets.ReadLed(index), Packets.Light, index);
        return data.Length == Packets.RecordLength ? data : throw new IOException($"LED {index} gave {data.Length} bytes.");
    }

    public void Write(int index, byte[] record, byte[] original) =>
        Request(Packets.WriteLed(index, record, original), Packets.Light, index);

    private byte[] Request(byte[] packet, byte command, int index)
    {
        HidD_FlushQueue(_handle); // a late reply must not pass for this one
        if (Transfer(packet, write: true) == 0) throw new IOException("The keypad did not accept a request.");
        var buffer = new byte[Packets.Length];
        for (var i = 0; i < 32; i++) // skip unsolicited broadcasts
        {
            var n = Transfer(buffer, write: false);
            if (n == 0) break;
            if (n != Packets.Length || Packets.Parse(buffer, command, index) is not { } reply) continue;
            return reply.Status == 0 ? reply.Data : throw new IOException($"The keypad refused a request (status {reply.Status}).");
        }
        throw new IOException("The keypad did not answer.");
    }

    private int Transfer(byte[] buffer, bool write)
    {
        var overlapped = new NativeOverlapped { EventHandle = _done.SafeWaitHandle.DangerousGetHandle() };
        _done.Reset();
        fixed (byte* data = buffer)
        {
            var ok = write
                ? WriteFile(_handle, data, buffer.Length, 0, &overlapped)
                : ReadFile(_handle, data, buffer.Length, 0, &overlapped);
            if (!ok && Marshal.GetLastPInvokeError() != IoPending)
                throw new IOException("Keypad I/O failed.", new Win32Exception());
            var finished = _done.WaitOne(TimeoutMs);
            if (!finished) CancelIoEx(_handle, &overlapped);
            // Wait for the kernel to let go of the buffer either way.
            if (!GetOverlappedResult(_handle, &overlapped, out var moved, true))
                return finished ? throw new IOException("Keypad I/O failed.", new Win32Exception()) : 0;
            return moved;
        }
    }

    public void Dispose()
    {
        _handle.Dispose();
        _done.Dispose();
    }

    private static List<string> Find()
    {
        var found = new List<string>();
        HidD_GetHidGuid(out var guid);
        var set = SetupDiGetClassDevs(in guid, 0, 0, 0x12); // present device interfaces
        if (set == -1) return found;
        try
        {
            var item = new InterfaceData { Size = sizeof(InterfaceData) };
            for (var i = 0; SetupDiEnumDeviceInterfaces(set, 0, in guid, i, ref item); i++)
            {
                SetupDiGetDeviceInterfaceDetail(set, ref item, null, 0, out var needed, 0);
                if (needed < 6) continue;
                var detail = new byte[needed];
                fixed (byte* d = detail)
                {
                    *(int*)d = IntPtr.Size == 8 ? 8 : 6;
                    if (!SetupDiGetDeviceInterfaceDetail(set, ref item, d, needed, out _, 0)) continue;
                    var path = new string((char*)(d + 4));
                    if (path.Contains($"vid_{Vid:x4}&pid_{Pid:x4}", StringComparison.OrdinalIgnoreCase) && Matches(path))
                        found.Add(path);
                }
            }
        }
        finally
        {
            SetupDiDestroyDeviceInfoList(set);
        }
        return found;
    }

    private static bool Matches(string path)
    {
        using var handle = CreateFile(path, 0, 3, 0, 3, 0, 0); // no access rights while looking
        if (handle.IsInvalid || !HidD_GetPreparsedData(handle, out var data)) return false;
        try
        {
            var caps = stackalloc ushort[32];
            return HidP_GetCaps(data, caps) == 0x00110000 && caps[0] == Usage && caps[1] == UsagePage &&
                   caps[2] == Packets.Length && caps[3] == Packets.Length;
        }
        finally
        {
            HidD_FreePreparsedData(data);
        }
    }

    [StructLayout(LayoutKind.Sequential)]
    private struct InterfaceData
    {
        public int Size;
        public Guid Class;
        public int Flags;
        public nint Reserved;
    }

    [LibraryImport("kernel32", EntryPoint = "CreateFileW", SetLastError = true, StringMarshalling = StringMarshalling.Utf16)]
    private static partial SafeFileHandle CreateFile(string name, uint access, uint share, nint security, uint disposition, uint flags, nint template);
    [LibraryImport("kernel32", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool WriteFile(SafeFileHandle file, byte* buffer, int count, nint done, NativeOverlapped* overlapped);
    [LibraryImport("kernel32", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool ReadFile(SafeFileHandle file, byte* buffer, int count, nint done, NativeOverlapped* overlapped);
    [LibraryImport("kernel32", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool GetOverlappedResult(SafeFileHandle file, NativeOverlapped* overlapped, out int moved, [MarshalAs(UnmanagedType.Bool)] bool wait);
    [LibraryImport("kernel32", SetLastError = true)] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool CancelIoEx(SafeFileHandle file, NativeOverlapped* overlapped);

    [LibraryImport("hid")] private static partial void HidD_GetHidGuid(out Guid guid);
    [LibraryImport("hid")] [return: MarshalAs(UnmanagedType.U1)] private static partial bool HidD_FlushQueue(SafeFileHandle file);
    [LibraryImport("hid")] [return: MarshalAs(UnmanagedType.U1)] private static partial bool HidD_GetPreparsedData(SafeFileHandle file, out nint data);
    [LibraryImport("hid")] [return: MarshalAs(UnmanagedType.U1)] private static partial bool HidD_FreePreparsedData(nint data);
    [LibraryImport("hid")] private static partial int HidP_GetCaps(nint data, ushort* caps);

    [LibraryImport("setupapi", EntryPoint = "SetupDiGetClassDevsW")]
    private static partial nint SetupDiGetClassDevs(in Guid guid, nint enumerator, nint parent, uint flags);
    [LibraryImport("setupapi")] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool SetupDiEnumDeviceInterfaces(nint set, nint info, in Guid guid, int index, ref InterfaceData data);
    [LibraryImport("setupapi", EntryPoint = "SetupDiGetDeviceInterfaceDetailW")] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool SetupDiGetDeviceInterfaceDetail(nint set, ref InterfaceData item, byte* detail, int size, out int needed, nint info);
    [LibraryImport("setupapi")] [return: MarshalAs(UnmanagedType.Bool)]
    private static partial bool SetupDiDestroyDeviceInfoList(nint set);
}
