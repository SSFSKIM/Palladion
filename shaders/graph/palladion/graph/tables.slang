// An array of an author's Params where it lies in memory (cpp/shaderc, whose own these are). Params goes from function to
// function by value, and a GPU keeps an array that does in memory of the pixel's own, copied for each: slow, the longer the
// array the more. In the code that is shipped each such field is one of these instead, which reads the entry it is asked for.
// An index outside the array reads its last entry: the shader was tried for those, and nothing of this may lead out of memory.
module tables;
// Named so that an author's own `Table` is not taken for one.

uint entry(int i, int count) { return min(uint(i), uint(count - 1)); }

public struct PldTable<T, W, let N : int> {
    uint* words;
    public __init(uint* at) { words = at; }
    public __subscript(int i) -> T { get { return bit_cast<T>(((W*)words)[int(entry(i, N))]); } }
    public int getCount() { return N; }
}
public struct PldTableOfFlags<let N : int> {
    uint* words;
    public __init(uint* at) { words = at; }
    public __subscript(int i) -> bool { get { return words[int(entry(i, N))] != 0u; } }
    public int getCount() { return N; }
}
public struct PldTableOfFlagRows<let C : int, let N : int> {
    uint* words;
    public __init(uint* at) { words = at; }
    public __subscript(int i) -> vector<bool, C> { get { return ((vector<uint, C>*)words)[int(entry(i, N))] != vector<uint, C>(0u); } }
    public int getCount() { return N; }
}
public struct PldTableOfMatrices<T : __BuiltinArithmeticType, let R : int, let C : int, let N : int> {
    uint* words;
    public __init(uint* at) { words = at; }
    public __subscript(int i) -> matrix<T, R, C> {
        get {
            matrix<T, R, C> m;
            const int first = int(entry(i, N)) * R;
            [ForceUnroll] for (int r = 0; r < R; ++r) m[r] = bit_cast<vector<T, C>>(((vector<uint, C>*)words)[first + r]);
            return m;
        }
    }
    public int getCount() { return N; }
}
