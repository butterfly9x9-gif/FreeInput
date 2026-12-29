namespace FreeInput.BehaviorMapping;

public sealed record Request(int Index, string[] Options);
public sealed record Decision(int Index, string? Selected, string[] Available, int[] Rivals);

public static class Resolver
{
    // Explicit mappings are already reserved. Unique historical choices take
    // precedence over alternatives. Equally strong claims never win by index.
    public static IEnumerable<Decision> Solve(Request[] requests, HashSet<string> reserved)
    {
        var taken = new HashSet<string>(reserved);
        var exclusive = requests.Where(r => r.Options.Length == 1)
            .GroupBy(r => r.Options[0]).ToArray();
        foreach (var group in exclusive)
        {
            var rows = group.ToArray();
            bool free = taken.Add(group.Key);
            foreach (var row in rows)
                yield return new(row.Index, free && rows.Length == 1 ? group.Key : null,
                    free ? [group.Key] : [], rows.Where(x => x != row).Select(x => x.Index).ToArray());
        }

        var graph = requests.Where(r => r.Options.Length != 1)
            .ToDictionary(r => r.Index, r => r.Options.Where(x => !taken.Contains(x)).ToArray());
        var match = new Dictionary<string, int>();
        foreach (var i in graph.Keys) Augment(i, match, [], graph);

        // An edge is forced only if removing it lowers maximum cardinality.
        // Start from the previous matching minus one edge; at most one
        // augmenting path is needed. Include *all* unmatched competitors.
        var chosen = match.ToDictionary(x => x.Value, x => x.Key);
        var waiting = graph.Keys.Where(i => !chosen.ContainsKey(i)).ToList();
        var forced = new Dictionary<int, string>();
        foreach (var (i, key) in chosen)
        {
            var trial = new Dictionary<string, int>(match);
            trial.Remove(key);
            var seen = new HashSet<string>();
            if (!waiting.Prepend(i).Any(j => Augment(j, trial, seen, graph, i, key)))
                forced[i] = key;
        }
        taken.UnionWith(forced.Values);
        foreach (var (i, options) in graph)
        {
            if (forced.TryGetValue(i, out var assigned))
            {
                yield return new(i, assigned, [assigned], []);
                continue;
            }
            var free = options.Where(x => !taken.Contains(x)).ToArray();
            var competitors = graph.Where(x => x.Key != i && x.Value.Intersect(free).Any())
                .Select(x => x.Key).ToArray();
            yield return new(i, null, free, competitors);
        }
    }

    static bool Augment(int i, Dictionary<string, int> match, HashSet<string> seen,
        Dictionary<int,string[]> graph, int skip = -1, string? blocked = null)
    {
        foreach (string key in graph[i])
        {
            if ((i == skip && key == blocked) || !seen.Add(key)) continue;
            if (!match.TryGetValue(key, out int previous) ||
                Augment(previous, match, seen, graph, skip, blocked))
            {
                match[key] = i;
                return true;
            }
        }
        return false;
    }
}
