// Both the standalone reader and a paused live session deliver ordered
// samples. Limit dispatcher work per turn without skipping any reports.
internal static class MonitorFrames
{
    internal const string Gap="{\"discontinuity\":true}";
    internal static List<string> Read(Func<string?> next){
        List<string> batch=[];
        for(int i=0;i<128;i++){
            var value=next();
            if(value==null)throw new System.IO.EndOfStreamException("输入监看已断开");
            if(value.Length==0)break;
            batch.Add(value);
        }
        return batch;
    }
}
