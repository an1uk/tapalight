namespace Tapalight.Core;

/// <summary>Four LED records on the keypad. Writes are never saved, so replugging restores them.</summary>
public interface ILedPort : IDisposable
{
    byte[] Read(int index);
    /// <param name="original">The user's own record, which bounds what may be written.</param>
    void Write(int index, byte[] record, byte[] original);
}

public static class Looks
{
    // Mode byte 00 is static; 02 is breathing at the fastest speed.
    private static readonly Dictionary<Status, (byte Mode, byte R, byte G, byte B)> All = new()
    {
        [Status.Running] = (0x00, 0, 0, 255),
        [Status.Attention] = (0x02, 255, 128, 0),
        [Status.Done] = (0x00, 0, 255, 0),
        [Status.Failed] = (0x00, 255, 0, 0),
    };

    public static byte[] Paint(byte[] original, Status status)
    {
        if (status == Status.Idle) return (byte[])original.Clone();
        var (mode, r, g, b) = All[status];
        var record = (byte[])original.Clone();
        (record[0x10], record[0x11], record[0x14], record[0x15], record[0x16]) = (mode, 0, r, g, b);
        return record;
    }

    public static bool IsOurs(byte[] record, byte[] original) =>
        original.Length == Packets.RecordLength &&
        Enum.GetValues<Status>().Any(s => record.AsSpan().SequenceEqual(Paint(original, s)));

    /// <summary>True if the first slot holds exactly one of the status colours.</summary>
    public static bool LooksPainted(byte[] record) =>
        All.Values.Any(l => record[0x10] == l.Mode && record[0x11] == 0 && record[0x14] == l.R && record[0x15] == l.G && record[0x16] == l.B);
}

public sealed class KeypadLights(LightingStore store)
{
    public bool Painted
    {
        get
        {
            // If the file cannot be read just now, assume a restore is still owed.
            try { return store.Load()?.Painted == true; }
            catch (Exception e) when (e is IOException or InvalidDataException or UnauthorizedAccessException) { return true; }
        }
    }

    public void Apply(ILedPort port, Status status)
    {
        var current = ReadAll(port);
        SavedLighting? saved;
        try { saved = store.Load(); }
        catch (InvalidDataException)
        {
            if (current.Any(Looks.LooksPainted))
                throw new InvalidOperationException($"Your saved lighting is damaged. Delete {store.Location}, then unplug the keypad and plug it in again.");
            saved = null;
        }

        var painted = saved?.Painted == true;
        if (status == Status.Idle && !painted) return;

        // Not painted: what the keypad shows is the user's own, whatever its colour.
        var originals = painted ? saved!.Records : current;
        if (status != Status.Idle) store.Save(new SavedLighting(true, originals)); // before any write

        for (var i = 0; i < Packets.LedCount; i++)
        {
            // Anything we did not put there was set by someone else: never overwrite it.
            if (!Looks.IsOurs(current[i], originals[i])) continue;
            var wanted = Looks.Paint(originals[i], status);
            if (current[i].AsSpan().SequenceEqual(wanted)) continue;
            port.Write(i, wanted, originals[i]);
            if (!port.Read(i).AsSpan().SequenceEqual(wanted)) throw new IOException($"LED {i} did not change");
        }

        if (status == Status.Idle) store.Save(new SavedLighting(false, originals));
    }

    private static byte[][] ReadAll(ILedPort port)
    {
        var records = new byte[Packets.LedCount][];
        for (var i = 0; i < Packets.LedCount; i++)
        {
            records[i] = port.Read(i);
            if (records[i].Length != Packets.RecordLength || !records[i].AsSpan().SequenceEqual(port.Read(i)))
                throw new IOException($"LED {i} could not be read reliably");
        }
        return records;
    }
}
