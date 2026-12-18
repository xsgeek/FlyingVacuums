using System.Net;
using Microsoft.AspNetCore.Builder;
using Microsoft.AspNetCore.Hosting;
using Microsoft.AspNetCore.Http;
using Microsoft.Extensions.DependencyInjection;
using Microsoft.Extensions.Logging;
using ModelContextProtocol.Protocol;

namespace FlyingVacuums.Host;

/// <summary>
/// MCP over HTTP at http://127.0.0.1:5077/mcp. It listens on loopback only, and every request needs the bearer token.
/// The Host and Origin headers must name this address too, so a web page can't reach it through DNS rebinding.
/// </summary>
internal static class McpWebHost
{
    public static WebApplication Build(SaverControl control, SceneDrafts drafts, string token, int port)
    {
        var builder = WebApplication.CreateSlimBuilder(new WebApplicationOptions { ContentRootPath = AppContext.BaseDirectory });
        builder.Logging.ClearProviders();
        builder.WebHost.ConfigureKestrel(k => k.Listen(IPAddress.Loopback, port));
        builder.Services.AddRouting();
        builder.Services.AddSingleton(control);
        builder.Services.AddSingleton(drafts);
        builder.Services
            .AddMcpServer(o => o.ServerInfo = new Implementation
            {
                Name = "flying-vacuums",
                Title = HostDefaults.ProductName,
                Version = typeof(McpWebHost).Assembly.GetName().Version?.ToString(3) ?? "0",
            })
            .WithHttpTransport(o => o.Stateless = true)
            .WithTools<SaverTools>()
            .WithTools<SceneTools>();

        var app = builder.Build();
        app.Use((context, next) => Guard(context, next, token, port));
        app.MapMcp("/mcp");
        return app;
    }

    internal static Task Guard(HttpContext context, Func<Task> next, string token, int port)
    {
        var request = context.Request;
        if (!IsThisAddress(request.Host.Host, request.Host.Port, port))
            return Refuse(context, StatusCodes.Status421MisdirectedRequest, "wrong Host");
        if (request.Headers.Origin.ToString() is { Length: > 0 } origin &&
            !(Uri.TryCreate(origin, UriKind.Absolute, out var o) && IsThisAddress(o.Host, o.Port, port)))
            return Refuse(context, StatusCodes.Status403Forbidden, "wrong Origin");
        var auth = request.Headers.Authorization.ToString();
        if (!auth.StartsWith("Bearer ", StringComparison.Ordinal) || !AccessToken.Matches(token, auth[7..].Trim()))
        {
            context.Response.Headers.WWWAuthenticate = "Bearer";
            return Refuse(context, StatusCodes.Status401Unauthorized, "no token or a wrong one");
        }
        return next();
    }

    private static bool IsThisAddress(string host, int? givenPort, int port) =>
        givenPort == port && (host == "127.0.0.1" || host.Equals("localhost", StringComparison.OrdinalIgnoreCase));

    private static Task Refuse(HttpContext context, int status, string why)
    {
        context.Response.StatusCode = status;
        return context.Response.WriteAsync(why);
    }
}
