using System.Text.Json;

namespace Tapalight.Core;

/// <summary>The user's own lighting, and whether a status colour may still be on the keypad.</summary>
public sealed record SavedLighting(bool Painted, byte[][] Records);

public sealed class LightingStore(string path)
{
    public string Location => path;

    private sealed record File_(bool Painted, string[] Records);

    /// <summary>Null if there is no file. Throws InvalidDataException if it cannot be trusted.</summary>
    public SavedLighting? Load()
    {
        if (!File.Exists(path)) return null;
        try
        {
            var f = JsonSerializer.Deserialize<File_>(File.ReadAllText(path));
            var records = f?.Records?.Select(Convert.FromHexString).ToArray();
            if (records?.Length != Packets.LedCount || records.Any(r => r.Length != Packets.RecordLength))
                throw new InvalidDataException("lighting file is incomplete");
            return new SavedLighting(f!.Painted, records);
        }
        catch (Exception e) when (e is JsonException or FormatException or ArgumentException)
        {
            throw new InvalidDataException("lighting file is damaged", e);
        }
    }

    public void Save(SavedLighting saved)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(Path.GetFullPath(path))!);
        var temp = path + ".tmp";
        using (var stream = new FileStream(temp, FileMode.Create, FileAccess.Write))
        {
            JsonSerializer.Serialize(stream, new File_(saved.Painted, saved.Records.Select(Convert.ToHexString).ToArray()));
            stream.Flush(true);
        }
        File.Move(temp, path, true);
    }
}
