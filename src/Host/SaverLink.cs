using System.Collections.Concurrent;
using System.IO.Pipes;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;

namespace FlyingVacuums.Host;

/// <summary>
/// The host's end of \\.\pipe\FlyingVacuums. The saver connects when it starts (if the host runs) and sends
/// {"event": "hello"} with its status, then {"event": "status"} every 10 seconds. The host sends commands
/// {"id": n, "cmd": ...} and the saver answers each with {"id": n, "ok": true|false, ...}. One JSON object per line.
/// Only the signed-in user can open the pipe.
/// </summary>
internal sealed class SaverLink(string pipeName) : IAsyncDisposable
{
    private readonly CancellationTokenSource stopping = new();
    private readonly Lock gate = new();
    private Connection? current;
    private long nextId;
    private Task? accepting;

    /// <summary>Raised (on a thread-pool thread) when the saver connects, reports or goes away.</summary>
    public event Action? Changed;

    /// <summary>The saver's last hello or status, or null when no saver is connected.</summary>
    public JsonObject? Status
    {
        get
        {
            lock (gate) return current?.Status?.DeepClone() as JsonObject;
        }
    }

    public int? Pid
    {
        get
        {
            lock (gate) return current?.Pid;
        }
    }

    public void Start() => accepting = Task.Run(() => AcceptAsync(stopping.Token));

    /// <summary>Sends a command to the running saver and waits for its answer.</summary>
    /// <exception cref="HostException">No saver is connected, it went away, or it took too long.</exception>
    public async Task<JsonObject> SendAsync(string command, JsonObject? arguments, TimeSpan timeout)
    {
        Connection? connection;
        lock (gate) connection = current;
        if (connection is null) throw new HostException("The screen saver is not running.");
        var id = Interlocked.Increment(ref nextId);
        var message = arguments?.DeepClone() as JsonObject ?? new JsonObject();
        message["id"] = id;
        message["cmd"] = command;
        var answer = new TaskCompletionSource<JsonObject>(TaskCreationOptions.RunContinuationsAsynchronously);
        connection.Pending[id] = answer;
        try
        {
            await connection.WriteAsync(message.ToJsonString()).ConfigureAwait(false);
            return await answer.Task.WaitAsync(timeout).ConfigureAwait(false);
        }
        catch (TimeoutException)
        {
            throw new HostException($"The screen saver did not answer '{command}' in time.");
        }
        catch (IOException)
        {
            throw new HostException("The screen saver went away.");
        }
        finally
        {
            connection.Pending.TryRemove(id, out _);
        }
    }

    /// <summary>Waits until a saver says hello (any saver, or the one with this process id).</summary>
    public async Task<bool> WaitForHelloAsync(int? pid, TimeSpan timeout)
    {
        var until = DateTime.UtcNow + timeout;
        while (DateTime.UtcNow < until)
        {
            var now = Pid;
            if (now is not null && (pid is null || now == pid)) return true;
            await Task.Delay(100).ConfigureAwait(false);
        }
        return false;
    }

    private async Task AcceptAsync(CancellationToken cancel)
    {
        while (!cancel.IsCancellationRequested)
        {
            NamedPipeServerStream? server = null;
            try
            {
                server = new NamedPipeServerStream(pipeName, PipeDirection.InOut,
                    NamedPipeServerStream.MaxAllowedServerInstances, PipeTransmissionMode.Byte,
                    PipeOptions.Asynchronous | PipeOptions.CurrentUserOnly);
                await server.WaitForConnectionAsync(cancel).ConfigureAwait(false);
                var connection = new Connection(server);
                server = null;
                _ = Task.Run(() => ServeAsync(connection, cancel), CancellationToken.None);
            }
            catch (OperationCanceledException)
            {
                break;
            }
            catch (IOException e)
            {
                HostLog.Write($"pipe: {e.Message}");
                await Task.Delay(1000, cancel).ConfigureAwait(false);
            }
            finally
            {
                if (server is not null) await server.DisposeAsync().ConfigureAwait(false);
            }
        }
    }

    private async Task ServeAsync(Connection connection, CancellationToken cancel)
    {
        try
        {
            using var reader = new StreamReader(connection.Stream, new UTF8Encoding(false), false, 4096, leaveOpen: true);
            while (!cancel.IsCancellationRequested && await reader.ReadLineAsync(cancel).ConfigureAwait(false) is { } line)
            {
                JsonObject? message;
                try
                {
                    message = JsonNode.Parse(line) as JsonObject;
                }
                catch (JsonException)
                {
                    continue;
                }
                if (message is null) continue;
                if (message["event"]?.GetValue<string>() is "hello" or "status")
                {
                    var isNew = false;
                    lock (gate)
                    {
                        isNew = current != connection;
                        connection.Status = message;
                        connection.Pid = message["pid"]?.GetValue<int>();
                        current = connection;
                    }
                    if (isNew) HostLog.Write($"saver {connection.Pid} connected ({message["window"]}, {message["module"]})");
                    Changed?.Invoke();
                }
                else if (message["id"] is JsonValue id && id.TryGetValue(out long n) && connection.Pending.TryRemove(n, out var answer))
                {
                    answer.TrySetResult(message);
                }
            }
        }
        catch (Exception e) when (e is IOException or OperationCanceledException or ObjectDisposedException)
        {
        }
        finally
        {
            var wasCurrent = false;
            lock (gate)
            {
                if (current == connection)
                {
                    current = null;
                    wasCurrent = true;
                }
            }
            foreach (var pending in connection.Pending.Values) pending.TrySetException(new IOException("gone"));
            await connection.Stream.DisposeAsync().ConfigureAwait(false);
            if (wasCurrent)
            {
                HostLog.Write($"saver {connection.Pid} went away");
                Changed?.Invoke();
            }
        }
    }

    public async ValueTask DisposeAsync()
    {
        await stopping.CancelAsync().ConfigureAwait(false);
        if (accepting is not null) await accepting.ConfigureAwait(false);
        Connection? connection;
        lock (gate) connection = current;
        if (connection is not null) await connection.Stream.DisposeAsync().ConfigureAwait(false);
        stopping.Dispose();
    }

    private sealed class Connection(NamedPipeServerStream stream)
    {
        private readonly SemaphoreSlim writing = new(1, 1);

        public NamedPipeServerStream Stream { get; } = stream;
        public ConcurrentDictionary<long, TaskCompletionSource<JsonObject>> Pending { get; } = new();
        public JsonObject? Status { get; set; }
        public int? Pid { get; set; }

        public async Task WriteAsync(string line)
        {
            var bytes = Encoding.UTF8.GetBytes(line + "\n");
            await writing.WaitAsync().ConfigureAwait(false);
            try
            {
                await Stream.WriteAsync(bytes).ConfigureAwait(false);
                await Stream.FlushAsync().ConfigureAwait(false);
            }
            finally
            {
                writing.Release();
            }
        }
    }
}

/// <summary>A failure to report to the person or the AI as it is: the message is written for them.</summary>
internal sealed class HostException(string message) : Exception(message);
