#pragma once
#include "SPH/Core/SimulationEngine.h"
#include "SPH/Core/SceneBlueprint.h"

bool aabbTriangleIntersect(const Vec3f& boxMin, const Vec3f& boxMax,
                           const Vec3f& t0, const Vec3f& t1, const Vec3f& t2);

/*
    Spatial hash of the mesh triangles on the particles' cell grid, laid out like the particle hash maps: bucket h holds
    the triangles indices[hashMap[h]] .. indices[hashMap[h + 1]], and hashMap has GetHashMapSize() + 1 entries.

    A triangle is put in every cell that has a point within interactionDistance of it, so a particle only needs the
    bucket of its own cell. A bucket holds each triangle at most once; colliding cells can add triangles that are far
    away, which the force's distance check ignores.
*/
struct MeshMetadata
{
    Array<uint32> hashMap;
    Array<uint32> indices;

    MeshMetadata(float cellSize, float interactionDistance, ArrayView<Graphics::BasicIndexedMesh::Triangle> triangles);

    uintMem GetHashMapSize() const { return hashMap.Count() - 1; }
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
