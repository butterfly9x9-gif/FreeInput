// One owner from prepare through a confirmed close. A failed release must
// keep both the handle and its retry path, even when the plan is invalidated.
internal sealed class RuntimeRelease
{
    Func<bool>? close;
    internal bool Pending=>close!=null;
    internal void Own(Func<bool> release){
        if(Pending)throw new InvalidOperationException("仍有待释放的输出");
        close=release;
    }
    internal bool TryClose(Action<int> delay){
        if(close==null)return true;
        for(int i=0;i<4;i++){
            if(i!=0)delay(250);
            if(!close())continue;
            close=null;
            return true;
        }
        return false;
    }
}
