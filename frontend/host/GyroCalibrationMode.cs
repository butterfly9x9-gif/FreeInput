using System.Text.Json.Nodes;
namespace Mapper.Frontend;
internal static class GyroCalibrationMode {
 internal static bool IsPassthrough(JsonNode draft){
  var module=draft["gyro"]?["module"]?.ToString();
  return draft["gyroEnabled"]?.GetValue<bool>()==true && draft["gyro"]?["postureMode"]?.GetValue<bool>()!=true && module!=null &&
   draft["routes"]?[module]?.ToString()=="imu:virtual" && draft["aim"]?[module]?["imuMode"]?.ToString()=="直接穿透";
 }
 internal static object PassthroughStatus()=>new {status="NOT_REQUIRED",reason="raw-passthrough"};
}
