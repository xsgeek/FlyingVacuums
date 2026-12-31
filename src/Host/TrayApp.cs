using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;

namespace FlyingVacuums.Host;

/// <summary>The notification-area icon and its menu.</summary>
internal sealed class TrayApp : ApplicationContext
{
    private readonly SaverControl control;
    private readonly SceneDrafts drafts;
    private readonly ModuleInbox inbox;
    private readonly NotifyIcon icon;
    private readonly ToolStripMenuItem draftsItem = new("New modules to approve");
    private readonly ToolStripMenuItem shareItem = new("Save a module as a zip");
    private readonly ToolStripMenuItem statusItem = new() { Enabled = false };
    private readonly ToolStripMenuItem startItem = new("Start the screen saver");
    private readonly ToolStripMenuItem blackItem = new("Black screen for an hour");
    private readonly ToolStripMenuItem stopItem = new("Stop the screen saver");
    private readonly SynchronizationContext ui;
    private Action? tipClicked; // what a click on the notification showing now does

    public TrayApp(SaverControl control, SceneDrafts drafts, ModuleInbox inbox, string? problem)
    {
        this.control = control;
        this.drafts = drafts;
        this.inbox = inbox;
        ui = SynchronizationContext.Current ?? new WindowsFormsSynchronizationContext();
        startItem.Click += (_, _) => Act(() => control.StartAsync(null, null, "once"));
        blackItem.Click += (_, _) => Act(() => control.BlackAsync(60, null));
        stopItem.Click += (_, _) => Act(control.StopAsync);
        var menu = new ContextMenuStrip();
        menu.Items.AddRange(new ToolStripItem[]
        {
            statusItem, new ToolStripSeparator(), startItem, blackItem, stopItem, new ToolStripSeparator(),
            new ToolStripMenuItem("Settings…", null, (_, _) => OpenSettings()),
            new ToolStripMenuItem("Add a module…", null, (_, _) => AddModule()),
            draftsItem, shareItem,
            new ToolStripMenuItem("Copy the Claude Code setup command", null, (_, _) => CopySetup()),
            new ToolStripSeparator(),
            new ToolStripMenuItem("Exit", null, (_, _) => ExitThread()),
        });
        icon = new NotifyIcon
        {
            Icon = (Environment.ProcessPath is { } exe ? Icon.ExtractAssociatedIcon(exe) : null) ?? SystemIcons.Application,
            ContextMenuStrip = menu,
            Visible = true,
        };
        icon.DoubleClick += (_, _) => OpenSettings();
        icon.BalloonTipClicked += (_, _) => tipClicked?.Invoke();
        menu.Opening += (_, _) => FillDrafts();
        inbox.Ready += (id, name, replaces) => ui.Post(_ => Tell(
            $"{name} is ready. Click here to see it and choose Approve or Reject." +
            (replaces ? $" Approving it replaces the {id} you have now." : ""), ToolTipIcon.Info,
            () => Act(() => drafts.PreviewAsync(id))), null);
        inbox.Failed += (file, why) => ui.Post(_ => Tell($"{file} was not added. {why}", ToolTipIcon.Warning), null);
        drafts.Decided += (id, state) => ui.Post(_ => Tell(
            state == "approved" ? $"{id} was added to the screen saver's modules." : $"{id}: {state}.", ToolTipIcon.Info), null);
        control.Link.Changed += () => ui.Post(_ => Show(), null);
        Show();
        if (problem is not null) Tell(problem, ToolTipIcon.Warning);
    }

    private void Show()
    {
        var status = control.Link.Status;
        string text;
        if (status is null)
        {
            text = "Not running";
        }
        else
        {
            var mode = status["mode"]?.GetValue<string>();
            var reason = status["reason"]?.GetValue<string>();
            text = $"Running {status["module"]}, {mode}" + (string.IsNullOrEmpty(reason) ? "" : $" ({reason})");
        }
        statusItem.Text = text;
        startItem.Enabled = status is null || status["mode"]?.GetValue<string>() != "full";
        stopItem.Enabled = status is not null;
        var tip = $"{HostDefaults.ProductName}: {text}";
        icon.Text = tip.Length > 127 ? tip[..127] : tip;
    }

    private void Act(Func<Task<System.Text.Json.Nodes.JsonObject>> action) =>
        _ = Task.Run(async () =>
        {
            try
            {
                await action().ConfigureAwait(false);
            }
            catch (HostException e)
            {
                ui.Post(_ => Tell(e.Message, ToolTipIcon.Warning), null);
            }
        });

    private void Tell(string text, ToolTipIcon kind, Action? clicked = null)
    {
        tipClicked = clicked;
        icon.ShowBalloonTip(5000, HostDefaults.ProductName, text.Length > 255 ? text[..254] + "…" : text, kind);
    }

    private void AddModule()
    {
        using var dialog = new OpenFileDialog { Title = "Add a module", Filter = "Modules (*.zip)|*.zip" };
        if (dialog.ShowDialog() != DialogResult.OK) return;
        var path = dialog.FileName;
        _ = Task.Run(() => inbox.AddAsync(path));
    }

    private void SaveModule(string id)
    {
        using var dialog = new SaveFileDialog { Title = "Save a module as a zip", Filter = "Modules (*.zip)|*.zip", FileName = id + ".zip" };
        if (dialog.ShowDialog() != DialogResult.OK) return;
        try
        {
            drafts.SaveZip(id, dialog.FileName);
        }
        catch (Exception e) when (e is HostException or IOException or UnauthorizedAccessException)
        {
            Tell(e.Message, ToolTipIcon.Warning);
        }
    }

    // New modules, from AI agents or zips: preview one (with Approve and Reject) or delete it. Approved ones can be shared.
    private void FillDrafts()
    {
        draftsItem.DropDownItems.Clear();
        var list = drafts.List();
        foreach (var d in list["drafts"]!.AsArray())
        {
            var id = d!["id"]!.GetValue<string>();
            var state = d["state"]!.GetValue<string>();
            var name = d["name"]?.GetValue<string>() is { Length: > 0 } n ? $"{n} ({id})" : id;
            var item = new ToolStripMenuItem($"{name}: {state}");
            if (state != "approved" && state != "none")
            {
                item.DropDownItems.Add(new ToolStripMenuItem("Preview…", null, (_, _) => Act(() => drafts.PreviewAsync(id)))
                    { Enabled = state != "previewing" });
                item.DropDownItems.Add(new ToolStripMenuItem("Delete", null, (_, _) => drafts.Delete(id))
                    { Enabled = state != "previewing" });
            }
            draftsItem.DropDownItems.Add(item);
        }
        if (draftsItem.DropDownItems.Count == 0) draftsItem.DropDownItems.Add(new ToolStripMenuItem("None") { Enabled = false });
        draftsItem.DropDownItems.Add(new ToolStripSeparator());
        draftsItem.DropDownItems.Add(new ToolStripMenuItem("Open the modules folder", null, (_, _) =>
        {
            Directory.CreateDirectory(drafts.ModulesFolder);
            Process.Start(new ProcessStartInfo(drafts.ModulesFolder) { UseShellExecute = true })?.Dispose();
        }));

        shareItem.DropDownItems.Clear();
        foreach (var m in list["approved"]!.AsArray())
        {
            var id = m!["id"]!.GetValue<string>();
            var name = m["name"]?.GetValue<string>() is { Length: > 0 } n ? $"{n} ({id})" : id;
            shareItem.DropDownItems.Add(new ToolStripMenuItem(name + "…", null, (_, _) => SaveModule(id)));
        }
        if (shareItem.DropDownItems.Count == 0)
            shareItem.DropDownItems.Add(new ToolStripMenuItem("None added yet") { Enabled = false });
    }

    private void OpenSettings()
    {
        try
        {
            var start = new ProcessStartInfo(control.SaverPath) { UseShellExecute = false };
            start.ArgumentList.Add("/c");
            Process.Start(start)?.Dispose();
        }
        catch (Exception e) when (e is HostException or System.ComponentModel.Win32Exception)
        {
            Tell(e.Message, ToolTipIcon.Warning);
        }
    }

    private void CopySetup()
    {
        Clipboard.SetText(SetupCommand(Environment.ProcessPath ?? "FlyingVacuums.Host.exe"));
        Tell("Copied. Run it in a terminal to add the screen saver's tools to Claude Code.", ToolTipIcon.Info);
    }

    /// <summary>Closes the host from any thread (an install replacing it, for one).</summary>
    public void RequestExit() => ui.Post(_ => ExitThread(), null);

    internal static string SetupCommand(string hostPath) =>
        $"claude mcp add --scope user flying-vacuums -- \"{hostPath}\" mcp";

    protected override void ExitThreadCore()
    {
        icon.Visible = false;
        icon.Dispose();
        base.ExitThreadCore();
    }
}
