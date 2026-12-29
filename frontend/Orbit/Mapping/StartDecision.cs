// One prompt per attempt, even when the same workspace revision is retried.
// Invalidation also wakes a start waiting for a page that no longer exists.
internal sealed class StartDecision(long version)
{
    readonly TaskCompletionSource<bool> completion=new(TaskCreationOptions.RunContinuationsAsynchronously);
    internal string Id {get;}=Guid.NewGuid().ToString("N");
    internal Task<bool> Answer=>completion.Task;
    internal void Resolve(long revision,string? id,bool accepted){
        if(revision==version&&id==Id)completion.TrySetResult(accepted);
    }
    internal void Cancel()=>completion.TrySetResult(false);
}
