using System.IO.Pipes;

namespace Tapalight;

/// <summary>A pipe only this Windows user can open, so the installer can ask a running app to quit.</summary>
internal static class Control
{
    private static string Name => "Tapalight-" + Environment.UserName;

    public static void Serve(Func<string, string> handle)
    {
        var thread = new Thread(() =>
        {
            while (true)
            {
                try
                {
                    using var pipe = new NamedPipeServerStream(Name, PipeDirection.InOut, 1, PipeTransmissionMode.Byte, PipeOptions.CurrentUserOnly);
                    pipe.WaitForConnection();
                    using var reader = new StreamReader(pipe, leaveOpen: true);
                    using var writer = new StreamWriter(pipe, leaveOpen: true) { AutoFlush = true };
                    if (reader.ReadLine() is { } command) writer.WriteLine(handle(command));
                    pipe.WaitForPipeDrain();
                }
                catch (IOException)
                {
                    Thread.Sleep(200);
                }
            }
        }) { IsBackground = true, Name = "control" };
        thread.Start();
    }

    /// <summary>The running app's answer, or null if none is running.</summary>
    public static string? Send(string command)
    {
        try
        {
            using var pipe = new NamedPipeClientStream(".", Name, PipeDirection.InOut, PipeOptions.CurrentUserOnly);
            pipe.Connect(1000);
            using var writer = new StreamWriter(pipe, leaveOpen: true) { AutoFlush = true };
            using var reader = new StreamReader(pipe, leaveOpen: true);
            writer.WriteLine(command);
            return reader.ReadLine();
        }
        catch (Exception e) when (e is TimeoutException or IOException or UnauthorizedAccessException)
        {
            return null;
        }
    }
}
