#pragma once
#include "SPH/Core/SimulationEngine.h"

bool aabbTriangleIntersect(const Vec3f& boxMin, const Vec3f& boxMax,
                           const Vec3f& t0, const Vec3f& t1, const Vec3f& t2);

template<typename T>
concept TriangleType = requires (const T& value)
{
    { value.GetPoint1() } -> std::same_as<Vec3f>;
    { value.GetPoint2() } -> std::same_as<Vec3f>;
    { value.GetPoint3() } -> std::same_as<Vec3f>;
};

struct MeshMetadata
{
    using Index = uintMem;
    struct CellData
    {
        Index start, end;
    };

    Array<CellData> hashMap;
    Array<Index> indices;

    template<TriangleType T>
    MeshMetadata(uintMem hashMapSize, float maxInteractionDistance, ArrayView<T> triangles);
    ~MeshMetadata() = default;

private:
    static auto CircularMod(auto a, auto n)
    {
        return ((a % n) + n) % n;
    }
};

template<IntegerType T, uintMem S>
class VectorRange
{
public:
    class Iterator;

    //Iterates x, then y, then z over [begin, end). An empty range on any axis yields nothing
    VectorRange(Vector<T, S> begin, Vector<T, S> end)
        : _begin(begin), _end(end)
    {
        if (begin.x >= end.x || begin.y >= end.y || begin.z >= end.z)
            _end = _begin;
    }

    Iterator Begin() const { return { _begin, _end, _begin }; }
    //Incrementing past the last cell wraps x and y back to begin and moves z to end
    Iterator End() const { return { _begin, _end, _begin == _end ? _begin : Vector<T, S>(_begin.x, _begin.y, _end.z) }; }
private:
    Vector<T, S> _begin, _end;
};

template<IntegerType T, uintMem S>
VectorRange(Vector<T, S>, Vector<T, S>) -> VectorRange<T, S>;

template<IntegerType T, uintMem S>
class VectorRange<T, S>::Iterator
{
public:
    Iterator(Vector<T, S> begin, Vector<T, S> end, Vector<T, S> it) 
        : begin(begin), end(end), it(it)
    {
    }
    Vector<T, S> operator*() const { return it; }

    Iterator& operator++()
    {
        ++it.x;

        if (it.x != end.x)
            return *this;

        it.x = begin.x;
        ++it.y;

        if (it.y != end.y)
            return *this;

        it.y = begin.y;
        ++it.z;

        return *this;
    }
    Iterator operator++(int)
    {
        Iterator copy = *this;
        ++(*this);
        return copy;
    }

    bool operator==(const Iterator& other) const { return it == other.it; }
private:
    Vector<T, S> begin, end, it;
};

template<IntegerType T, uintMem S>
auto begin(const VectorRange<T, S>& range) { return range.Begin(); }
template<IntegerType T, uintMem S>
auto end(const VectorRange<T, S>& range) { return range.End(); }

template<TriangleType T>
inline MeshMetadata::MeshMetadata(uintMem hashMapSize, float maxInteractionDistance, ArrayView<T> triangles)
{
    //Parentheses: braces would pick the initializer_list constructor and make one element
    Array<Array<Index>> hashMapIndices(hashMapSize);

    uintMem indexCount = 0;
    for (uintMem i = 0; i < triangles.Count(); ++i)
    {
        Vec3f p1 = triangles[i].GetPoint1();
        Vec3f p2 = triangles[i].GetPoint2();
        Vec3f p3 = triangles[i].GetPoint3();

        Vec3f min = Math::Min(Math::Min(p1, p2), p3);
        Vec3f max = Math::Max(Math::Max(p1, p2), p3);

        Vec3i32 minCell{ Math::Floor(min / maxInteractionDistance) - Vec3f(1.0f) };
        Vec3i32 maxCell{ Math::Ceil(max / maxInteractionDistance) + Vec3f(1.0f) };

        for (const Vec3i pos : VectorRange { minCell, maxCell})
        {
	        uint hash = SPH::SimulationEngine::GetHash(Vec3u(pos)) % hashMapSize;
            hashMapIndices[hash].AddBack(i);
            ++indexCount;
        }
    }

    indices.ReserveExactly(indexCount);
    hashMap.ReserveExactly(hashMapSize);
    for (auto& hashIndices : hashMapIndices)
    {
        uintMem start = indices.Count();
        uintMem end = start + hashIndices.Count();

        hashMap.AddBack(start, end);
        indices.Append(std::move(hashIndices));
    }
}
