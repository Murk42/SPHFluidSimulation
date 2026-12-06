#pragma once
#include "BlazeEngine/Core/BlazeEngineCoreDefines.h"
#include "BlazeEngine/Core/Math/Vector.h"
#include <cstddef>

using namespace Blaze;

namespace SPH
{
	struct DynamicParticle
	{
		Vec3f position;
		float pressure;
		Vec3f velocity;
		uint32 hash;
	};

	struct StaticParticle
	{
		Vec3f position;
		float pressure;
	};

	struct ParticleBehaviourParameters
	{
		//Particle dynamics constants
		float particleMass = 0.0f;
		float gasConstant = 0.0f;
		float elasticity = 0.0f;
		float viscosity = 0.0f;
		float gravityX = 0.0f;
		float gravityY = 0.0f;
		float gravityZ = 0.0f;

		//Particle simulation parameters
		float restDensity = 0.0f;
		float maxInteractionDistance = 0.0f;

		//Constants
		float selfDensity = 0.0f;
		float smoothingKernelConstant = 0.0f;
	};

	// These structs are duplicated for the kernels in source/SPH/Kernels/SPHFunctions.cpp, which pins the same numbers.
	static_assert(sizeof(DynamicParticle) == 32 && offsetof(DynamicParticle, velocity) == 16, "DynamicParticle layout changed, update SPHFunctions.cpp");
	static_assert(sizeof(StaticParticle) == 16, "StaticParticle layout changed, update SPHFunctions.cpp");
	static_assert(sizeof(ParticleBehaviourParameters) == 44, "ParticleBehaviourParameters layout changed, update SPHFunctions.cpp");
}