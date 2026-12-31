namespace FlyingVacuums.Host;

/// <summary>
/// Turns what people put in the modules folder (a module's zip, or its folder) into drafts, which play only once
/// approved in the preview. It watches the folder, and looks once at the start for what came while the host was
/// closed. What it has read moves to the imported folder: nothing is deleted, and nothing is read twice.
/// </summary>
internal sealed class ModuleInbox(SceneDrafts drafts, string importedFolder) : IDisposable
{
    private static readonly TimeSpan Settle = TimeSpan.FromMilliseconds(750);  // unchanged this long: copying is over
    private static readonly TimeSpan FolderSettle = TimeSpan.FromSeconds(3);  // its files may be copied one by one
    private static readonly TimeSpan Again = TimeSpan.FromSeconds(10);        // for a file still being copied

    private readonly SemaphoreSlim changed = new(1); // 1: look once at the start
    private readonly CancellationTokenSource closing = new();
    private FileSystemWatcher? watcher;

    /// <summary>Raised (on a worker thread) with the draft's id and name, and whether it would replace an approved module.</summary>
    public event Action<string, string, bool>? Ready;

    /// <summary>Raised (on a worker thread) with the file's name and what is wrong with it.</summary>
    public event Action<string, string>? Failed;

    public void Start()
    {
        Directory.CreateDirectory(drafts.ModulesFolder);
        watcher = new FileSystemWatcher(drafts.ModulesFolder)
        {
            NotifyFilter = NotifyFilters.FileName | NotifyFilters.DirectoryName | NotifyFilters.LastWrite | NotifyFilters.Size,
        };
        watcher.Created += (_, _) => changed.Release();
        watcher.Changed += (_, _) => changed.Release();
        watcher.Renamed += (_, _) => changed.Release();
        watcher.Deleted += (_, _) => changed.Release();
        watcher.Error += (_, _) => changed.Release();
        watcher.EnableRaisingEvents = true;
        _ = Task.Run(RunAsync);
    }

    private async Task RunAsync()
    {
        var waiting = false; // something was still being copied
        try
        {
            while (true)
            {
                await changed.WaitAsync(waiting ? Again : Timeout.InfiniteTimeSpan, closing.Token).ConfigureAwait(false);
                while (changed.Wait(0)) { } // many changes, one look
                try
                {
                    waiting = !await ScanAsync().ConfigureAwait(false);
                }
                catch (Exception e) when (e is IOException or UnauthorizedAccessException)
                {
                    HostLog.Write($"the modules folder could not be read: {e.Message}");
                    waiting = true;
                }
            }
        }
        catch (OperationCanceledException)
        {
            // The host is closing.
        }
    }

    /// <summary>Takes in everything new in the modules folder. False if something there was still being copied.</summary>
    internal async Task<bool> ScanAsync()
    {
        var done = true;
        foreach (var path in drafts.NewInModulesFolder())
        {
            if (!await IsStillAsync(path).ConfigureAwait(false))
            {
                done = false;
                continue;
            }
            await TakeAsync(path, move: true).ConfigureAwait(false);
        }
        return done;
    }

    /// <summary>Takes in one zip from anywhere (the tray's Add a module) and leaves the file where it is.</summary>
    public Task AddAsync(string path) => TakeAsync(path, move: false);

    private async Task TakeAsync(string path, bool move)
    {
        var name = Path.GetFileName(path);
        try
        {
            ModuleZip.Module? module = null;
            string? problem = null;
            try
            {
                module = Directory.Exists(path) ? ModuleZip.ReadFolder(path) : ModuleZip.Read(path);
            }
            catch (HostException e)
            {
                problem = e.Message;
            }
            if (move) MoveAside(path); // before the test: the saver must not find it, and a crash must not repeat it
            if (module is null)
            {
                Fail(name, problem!);
                return;
            }
            var (report, _) = await drafts.SubmitAsync(module.Scene, module.Pictures).ConfigureAwait(false);
            if (report["ok"]?.GetValue<bool>() != true)
            {
                Fail(name, report["errors"]?.AsArray().FirstOrDefault()?.GetValue<string>() ?? "it did not pass its test run");
                return;
            }
            var id = report["draft"]!.GetValue<string>();
            Ready?.Invoke(id, module.Scene["name"]?.GetValue<string>() ?? id, drafts.IsApproved(id));
        }
        catch (HostException e)
        {
            Fail(name, e.Message);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException or System.ComponentModel.Win32Exception)
        {
            Fail(name, e.Message);
        }
    }

    private void Fail(string name, string problem)
    {
        HostLog.Write($"{name} was not added: {problem}");
        Failed?.Invoke(name, problem);
    }

    private void MoveAside(string path)
    {
        Directory.CreateDirectory(importedFolder);
        var stem = Path.GetFileNameWithoutExtension(path);
        var extension = Path.GetExtension(path);
        var target = Path.Combine(importedFolder, stem + extension);
        for (var i = 2; Path.Exists(target); ++i) target = Path.Combine(importedFolder, $"{stem} ({i}){extension}");
        Directory.Move(path, target); // files too
    }

    // Whether a file or folder has stopped changing and nothing is writing to it.
    private static async Task<bool> IsStillAsync(string path)
    {
        try
        {
            var before = Look(path);
            await Task.Delay(Directory.Exists(path) ? FolderSettle : Settle).ConfigureAwait(false);
            return before == Look(path);
        }
        catch (Exception e) when (e is IOException or UnauthorizedAccessException)
        {
            return false;
        }

        static (int, long, DateTime) Look(string path)
        {
            FileInfo[] files = Directory.Exists(path)
                ? new DirectoryInfo(path).EnumerateFiles().Take(ModuleZip.MaxFiles + 1).ToArray()
                : [new FileInfo(path)];
            foreach (var f in files)
                using (new FileStream(f.FullName, FileMode.Open, FileAccess.Read, FileShare.Read)) { } // fails while it is written
            return (files.Length, files.Sum(f => f.Length), files.Select(f => f.LastWriteTimeUtc).DefaultIfEmpty().Max());
        }
    }

    public void Dispose()
    {
        closing.Cancel();
        watcher?.Dispose();
    }
}
