using System.Net;
using FlyingVacuums.Host;

namespace FlyingVacuums.Host.Tests;

[TestClass]
public sealed class HostDefaultsTests
{
    [TestMethod]
    public void McpUrl_IsLoopbackOnly()
    {
        Assert.IsTrue(IPAddress.IsLoopback(IPAddress.Parse(HostDefaults.McpUrl.Host)));
    }

    [TestMethod]
    public void McpUrl_UsesTheMcpPath()
    {
        Assert.AreEqual("/mcp", HostDefaults.McpUrl.AbsolutePath);
        Assert.AreEqual(HostDefaults.McpPort, HostDefaults.McpUrl.Port);
    }
}
