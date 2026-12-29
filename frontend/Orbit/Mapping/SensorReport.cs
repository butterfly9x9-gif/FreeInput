using System.Text.Json.Nodes;

internal sealed record SensorReport(string State,string Gravity,string Calibration,bool HasBias,int Samples)
{
    public bool CanCalibrate=>State=="paused"&&Calibration is "idle" or "ready" or "failed";
    public string GravityNotice=>Gravity switch{
        "rejected"=>"加速度计异常，已停用四元数，其他映射仍可用",
        "unconfirmed"=>"未确认加速度计数据，已停用四元数，其他映射仍可用",
        _=>""
    };
    public static SensorReport Read(JsonObject status)=>new(
        status["state"]!.ToString(),status["gravity"]!.ToString(),status["calibration"]!.ToString(),
        status["sessionBias"]!.GetValue<bool>(),status["calibrationSamples"]!.GetValue<int>());
}
