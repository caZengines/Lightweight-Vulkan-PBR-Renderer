module cube_direction;

// Vulkan face order: +X, -X, +Y, -Y, +Z, -Z.
public float3 faceDirection(uint face, float2 p) {
    switch (face) {
        case 0: return float3( 1,   -p.y, -p.x);
        case 1: return float3(-1,   -p.y,  p.x);
        case 2: return float3( p.x,  1,    p.y);
        case 3: return float3( p.x, -1,   -p.y);
        case 4: return float3( p.x, -p.y,  1);
        default:return float3(-p.x, -p.y, -1);
    }
}
