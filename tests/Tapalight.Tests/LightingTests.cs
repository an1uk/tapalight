using Tapalight.Core;

namespace Tapalight.Tests;

public sealed class LightingTests : IDisposable
{
    private readonly string _dir = Directory.CreateTempSubdirectory("tapalight").FullName;
    private LightingStore Store => new(Path.Combine(_dir, "lighting.json"));
    public void Dispose() => Directory.Delete(_dir, true);

    /// <summary>Made-up record: 16 header bytes, then a first slot with the given mode and colour.</summary>
    private static byte[] Record(byte mode, string rgb, byte seed)
    {
        var r = new byte[56];
        for (var i = 0; i < 16; i++) r[i] = (byte)(seed + i);
        r[0x10] = mode;
        r[0x12] = r[0x13] = 0x64;
        Convert.FromHexString(rgb).CopyTo(r, 0x14);
        return r;
    }

    private sealed class FakePort : ILedPort
    {
        public readonly byte[][] Records = [Record(0x54, "000000", 1), Record(0x54, "000000", 2), Record(0x00, "00FF00", 3), Record(0x64, "123456", 4)];
        public readonly List<int> Writes = [];
        public int FailAfterWrites = int.MaxValue;
        public Action<int>? BeforeWrite;
        public bool Unstable;
        private int _reads;

        public byte[] Read(int i)
        {
            var copy = (byte[])Records[i].Clone();
            if (Unstable) copy[1] = (byte)_reads++;
            return copy;
        }

        public void Write(int i, byte[] record, byte[] original)
        {
            Packets.WriteLed(i, record, original);
            BeforeWrite?.Invoke(i);
            if (Writes.Count >= FailAfterWrites) throw new IOException("unplugged");
            Writes.Add(i);
            Records[i] = (byte[])record.Clone();
        }

        public byte[][] Snapshot() => Records.Select(r => (byte[])r.Clone()).ToArray();
        public void Dispose() { }
    }

    [Fact]
    public void Info_request_has_the_expected_bytes_and_checksum()
    {
        var p = Packets.ReadInfo();
        Assert.Equal(64, p.Length);
        Assert.Equal("2192", Convert.ToHexString(p, 0, 2));
        Assert.Equal("04000000", Convert.ToHexString(p, 4, 4));
        ushort sum = 0;
        for (var i = 0; i < 64; i += 2) if (i != 2) sum += BitConverter.ToUInt16(p, i);
        Assert.Equal(sum, BitConverter.ToUInt16(p, 2));
    }

    [Fact]
    public void Write_packet_refuses_unknown_records_and_other_leds()
    {
        var original = Record(0x54, "000000", 1);
        Assert.Throws<ArgumentException>(() => Packets.WriteLed(0, new byte[56], original));
        Assert.Throws<ArgumentException>(() => Packets.WriteLed(4, original, original));
        var p = Packets.WriteLed(1, Looks.Paint(original, Status.Done), original);
        Assert.Equal((0x3C, 0x11, 1), (p[4], p[6], p[7]));
    }

    [Fact]
    public void Reply_must_match_the_request()
    {
        var reply = Packets.ReadLed(2);
        reply[4] = 60;
        Assert.NotNull(Packets.Parse(reply, 0x11, 2));
        Assert.Equal(56, Packets.Parse(reply, 0x11, 2)!.Value.Data.Length);
        Assert.Null(Packets.Parse(reply, 0x11, 1));
        Assert.Null(Packets.Parse(reply[..10], 0x11, 2));
    }

    [Fact]
    public void Attention_is_fast_breathing_amber_and_only_the_first_slot_changes()
    {
        var original = Record(0x54, "000000", 1);
        var painted = Looks.Paint(original, Status.Attention);
        Assert.Equal((0x02, "FF8000"), (painted[0x10], Convert.ToHexString(painted, 0x14, 3)));
        Assert.All(Enumerable.Range(0, 56).Where(i => original[i] != painted[i]), i => Assert.Contains(i, new[] { 0x10, 0x11, 0x14, 0x15, 0x16 }));
    }

    [Fact]
    public void Paint_then_idle_returns_the_users_own_lighting_even_if_it_was_solid_green()
    {
        var port = new FakePort();
        var own = port.Snapshot();
        var lights = new KeypadLights(Store);
        lights.Apply(port, Status.Done);
        Assert.True(lights.Painted);
        lights.Apply(port, Status.Idle);
        Assert.Equal(own, port.Records);
        Assert.False(lights.Painted);
    }

    [Fact]
    public void Painted_flag_is_on_disk_before_the_first_write()
    {
        var port = new FakePort();
        port.BeforeWrite = _ => Assert.True(Store.Load()!.Painted);
        new KeypadLights(Store).Apply(port, Status.Running);
        Assert.Equal(4, port.Writes.Count);
    }

    [Fact]
    public void Idle_without_having_painted_writes_nothing()
    {
        var port = new FakePort();
        new KeypadLights(Store).Apply(port, Status.Idle);
        Assert.Empty(port.Writes);
    }

    [Fact]
    public void A_new_status_keeps_the_captured_original()
    {
        var port = new FakePort();
        var own = port.Snapshot();
        var lights = new KeypadLights(Store);
        lights.Apply(port, Status.Running);
        lights.Apply(port, Status.Attention);
        lights.Apply(port, Status.Idle);
        Assert.Equal(own, port.Records);
    }

    [Fact]
    public void Lighting_set_by_something_else_while_painted_is_left_alone()
    {
        var port = new FakePort();
        var own = port.Snapshot();
        var lights = new KeypadLights(Store);
        lights.Apply(port, Status.Running);
        port.Records[2] = Record(0x04, "ABCDEF", 9);
        lights.Apply(port, Status.Attention);
        lights.Apply(port, Status.Idle);
        Assert.Equal(Record(0x04, "ABCDEF", 9), port.Records[2]);
        Assert.Equal(own[0], port.Records[0]);
    }

    [Fact]
    public void After_a_crash_the_next_start_restores_from_the_file()
    {
        var port = new FakePort();
        var own = port.Snapshot();
        new KeypadLights(Store).Apply(port, Status.Failed);
        new KeypadLights(Store).Apply(port, Status.Idle);
        Assert.Equal(own, port.Records);
    }

    [Fact]
    public void Unplugged_part_way_keeps_the_original_and_recovers()
    {
        var port = new FakePort { FailAfterWrites = 2 };
        var own = port.Snapshot();
        var lights = new KeypadLights(Store);
        Assert.Throws<IOException>(() => lights.Apply(port, Status.Running));
        Assert.True(lights.Painted);
        port.FailAfterWrites = int.MaxValue;
        lights.Apply(port, Status.Running);
        lights.Apply(port, Status.Idle);
        Assert.Equal(own, port.Records);
    }

    [Fact]
    public void Unstable_reads_write_nothing()
    {
        var port = new FakePort { Unstable = true };
        Assert.Throws<IOException>(() => new KeypadLights(Store).Apply(port, Status.Running));
        Assert.Empty(port.Writes);
    }

    [Fact]
    public void Corrupt_file_with_a_status_colour_showing_writes_nothing()
    {
        File.WriteAllText(Path.Combine(_dir, "lighting.json"), "{broken");
        var port = new FakePort();
        port.Records[0] = Looks.Paint(port.Records[0], Status.Attention);
        Assert.Throws<InvalidOperationException>(() => new KeypadLights(Store).Apply(port, Status.Running));
        Assert.Empty(port.Writes);
    }

    [Fact]
    public void A_locked_file_counts_as_painted_instead_of_throwing()
    {
        var lights = new KeypadLights(Store);
        lights.Apply(new FakePort(), Status.Running);
        using var held = new FileStream(Path.Combine(_dir, "lighting.json"), FileMode.Open, FileAccess.Read, FileShare.None);
        Assert.True(lights.Painted);
        Assert.Throws<IOException>(() => lights.Apply(new FakePort(), Status.Idle));
    }

    [Fact]
    public void The_damaged_file_message_names_the_file()
    {
        var path = Path.Combine(_dir, "lighting.json");
        File.WriteAllText(path, "{broken");
        var port = new FakePort();
        port.Records[0] = Looks.Paint(port.Records[0], Status.Attention);
        var error = Assert.Throws<InvalidOperationException>(() => new KeypadLights(Store).Apply(port, Status.Running));
        Assert.Contains(path, error.Message);
    }

    [Fact]
    public void Corrupt_file_with_ordinary_lighting_is_replaced()
    {
        File.WriteAllText(Path.Combine(_dir, "lighting.json"), "{broken");
        var port = new FakePort();
        port.Records[2] = Record(0x54, "000000", 3);
        var lights = new KeypadLights(Store);
        lights.Apply(port, Status.Running);
        Assert.True(lights.Painted);
    }
}
