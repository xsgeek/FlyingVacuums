using System.Diagnostics;
using System.Drawing;
using System.Windows.Forms;

namespace FlyingVacuums.Host;

/// <summary>The notification-area icon and its menu.</summary>
internal sealed class TrayApp : ApplicationContext
{
    private readonly SaverControl control;
    private readonly NotifyIcon icon;
    private readonly ToolStripMenuItem statusItem = new() { Enabled = false };
    private readonly ToolStripMenuItem startItem = new("Start the screen saver");
    private readonly ToolStripMenuItem blackItem = new("Black screen for an hour");
    private readonly ToolStripMenuItem stopItem = new("Stop the screen saver");
    private readonly SynchronizationContext ui;

    public TrayApp(SaverControl control, string? problem)
    {
        this.control = control;
        ui = SynchronizationContext.Current ?? new WindowsFormsSynchronizationContext();
        startItem.Click += (_, _) => Act(() => control.StartAsync(null, null, "once"));
        blackItem.Click += (_, _) => Act(() => control.BlackAsync(60, null));
        stopItem.Click += (_, _) => Act(control.StopAsync);
        var menu = new ContextMenuStrip();
        menu.Items.AddRange(new ToolStripItem[]
        {
            statusItem, new ToolStripSeparator(), startItem, blackItem, stopItem, new ToolStripSeparator(),
            new ToolStripMenuItem("Settings…", null, (_, _) => OpenSettings()),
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
        control.Link.Changed += () => ui.Post(_ => Show(), null);
        Show();
        if (problem is not null) icon.ShowBalloonTip(10_000, HostDefaults.ProductName, problem, ToolTipIcon.Warning);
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
                ui.Post(_ => icon.ShowBalloonTip(5000, HostDefaults.ProductName, e.Message, ToolTipIcon.Warning), null);
            }
        });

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
            icon.ShowBalloonTip(5000, HostDefaults.ProductName, e.Message, ToolTipIcon.Warning);
        }
    }

    private void CopySetup()
    {
        Clipboard.SetText(SetupCommand(Environment.ProcessPath ?? "FlyingVacuums.Host.exe"));
        icon.ShowBalloonTip(5000, HostDefaults.ProductName,
            "Copied. Run it in a terminal to add the screen saver's tools to Claude Code.", ToolTipIcon.Info);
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
