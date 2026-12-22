using System.Buffers.Binary;

namespace Tapalight.Core;

/// <summary>
/// The only packets this program can build: read device info, read an LED, or write an LED record
/// derived from that keypad's own. There is deliberately no save command.
/// </summary>
public static class Packets
{
    public const int Length = 64, LedCount = 4, RecordLength = 56;
    public const byte Info = 0x00, Light = 0x11;
    private const byte ReportId = 0x21, Echo = 0x92;

    public static byte[] ReadInfo() => Build(Info, 0, []);

    public static byte[] ReadLed(int index) => Build(Light, Check(index), []);

    public static byte[] WriteLed(int index, byte[] record, byte[] original)
    {
        if (!Looks.IsOurs(record, original)) throw new ArgumentException("refusing to write an unknown record", nameof(record));
        return Build(Light, Check(index), record);
    }

    /// <summary>Status and data if raw answers this request, else null (broadcasts and strays).</summary>
    public static (int Status, byte[] Data)? Parse(byte[] raw, byte command, int index)
    {
        if (raw.Length != Length || raw[0] != ReportId || raw[1] != Echo) return null;
        var word = BinaryPrimitives.ReadUInt16LittleEndian(raw.AsSpan(4));
        int length = word & 0x3FF, status = word >> 10;
        if (raw[6] != command || raw[7] != index || length < 4 || length > Length - 4) return null;
        return (status, raw[8..(4 + length)]);
    }

    private static int Check(int index) =>
        index is >= 0 and < LedCount ? index : throw new ArgumentException($"no LED {index}", nameof(index));

    private static byte[] Build(byte command, int index, byte[] data)
    {
        var p = new byte[Length];
        p[0] = ReportId;
        p[1] = Echo;
        BinaryPrimitives.WriteUInt16LittleEndian(p.AsSpan(4), (ushort)(4 + data.Length));
        p[6] = command;
        p[7] = (byte)index;
        data.CopyTo(p, 8);
        ushort sum = 0;
        for (var i = 0; i < Length; i += 2) sum += BinaryPrimitives.ReadUInt16LittleEndian(p.AsSpan(i));
        BinaryPrimitives.WriteUInt16LittleEndian(p.AsSpan(2), sum);
        return p;
    }
}
