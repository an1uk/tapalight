namespace Tapalight.Core;

/// <summary>A keypad that exists only in memory, for tests and --simulate.</summary>
public sealed class SimulatedPort : ILedPort
{
    public byte[][] Records { get; } = Enumerable.Range(0, Packets.LedCount).Select(i =>
    {
        var r = new byte[Packets.RecordLength];
        r[0] = (byte)(i + 1);
        r[0x10] = 0x54;
        return r;
    }).ToArray();

    public bool FailOnce { get; set; }

    public byte[] Read(int index)
    {
        if (FailOnce) { FailOnce = false; throw new IOException("stale handle"); }
        return (byte[])Records[index].Clone();
    }

    public void Write(int index, byte[] record, byte[] original)
    {
        Packets.WriteLed(index, record, original); // same refusal as the real keypad
        Records[index] = (byte[])record.Clone();
    }
    public void Dispose() { }
}
