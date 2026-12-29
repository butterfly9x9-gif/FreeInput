namespace FreeInput.Contracts;

// Signed 16-bit report scales shared by trajectory planning and wire encoding.
internal static class VirtualGyro
{
    internal const double Sony=16, Switch=13371.0/936, Switch2=16.433679195430518;
    internal static double AxisLimitDps(string model) => short.MaxValue/(model switch {
        "DS4" or "DSE"=>Sony,
        "Switch 1"=>Switch,
        "Switch 2"=>Switch2,
        _=>throw new System.NotSupportedException(model+" 不支持虚拟陀螺仪")
    });
}
