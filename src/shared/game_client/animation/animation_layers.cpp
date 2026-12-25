// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "animation_layers.h"

#include <algorithm>
#include <cctype>

#include "log/default_log_levels.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/bone.h"
#include "scene_graph/entity.h"
#include "scene_graph/skeleton_instance.h"

namespace mmo
{
	namespace
	{
		bool BelongsTo(const AnimationState* state, const AnimationStateSet* set)
		{
			return state != nullptr && set != nullptr && state->GetParent() == set;
		}
	}

	// ============================================================================
	// BodyMask

	void BodyMask::Build(const Skeleton* skeleton)
	{
		m_upperBody.clear();

		const Bone* spine = skeleton ? skeleton->GetBone("spine_01") : nullptr;
		if (!spine)
		{
			return;
		}

		m_anchorBone = spine->GetHandle();
		m_upperBody.assign(skeleton->GetNumBones(), 0.0f);

		for (uint16 i = 0; i < skeleton->GetNumBones(); ++i)
		{
			for (const Node* node = skeleton->GetBone(i); node; node = node->GetParent())
			{
				if (node == spine)
				{
					m_upperBody[i] = 1.0f;
					break;
				}
			}
		}
	}

	void BodyMask::Apply(AnimationState& state, const animation_layer::Type layer, const float lowerBodyWeight) const
	{
		if (!IsValid() || lowerBodyWeight >= 1.0f)
		{
			state.DestroyBlendMask();
			state.SetLayer(layer);
			return;
		}

		state.SetLayer(layer, m_anchorBone);
		state.CreateBlendMask(m_upperBody.size(), 0.0f);
		for (size_t i = 0; i < m_upperBody.size(); ++i)
		{
			state.SetBlendMaskEntry(static_cast<uint16>(i), std::max(m_upperBody[i], lowerBodyWeight));
		}
	}

	void BodyMask::Release(AnimationState& state)
	{
		state.SetEnabled(false);
		state.SetWeight(0.0f);
		state.DestroyBlendMask();
		state.SetLayer(animation_layer::Base);
	}

	// ============================================================================
	// LocomotionLayer

	void LocomotionLayer::SetDesired(const WeightedAnimClip* clips, const uint32 count)
	{
		if (count == 0)
		{
			// Mirrors the legacy behavior of SetTargetAnimState(nullptr): keep playing
			// whatever is active instead of fading to the bind pose.
			return;
		}

		ASSERT(count <= 2);
		m_desiredCount = count;
		for (uint32 i = 0; i < count; ++i)
		{
			m_desired[i] = clips[i];
		}
	}

	const WeightedAnimClip* LocomotionLayer::FindDesired(const AnimationState& state) const
	{
		for (uint32 i = 0; i < m_desiredCount; ++i)
		{
			if (m_desired[i].state == &state)
			{
				return &m_desired[i];
			}
		}
		return nullptr;
	}

	void LocomotionLayer::ApplyWeights(const float deltaTime, const float fadeDuration)
	{
		// First-ever assignment snaps straight to the desired set so freshly spawned units
		// don't blend in from the bind pose.
		const bool snap = m_active.empty();

		// Make sure every desired clip has an active entry to ramp.
		for (uint32 i = 0; i < m_desiredCount; ++i)
		{
			AnimationState* state = m_desired[i].state;
			if (!state)
			{
				continue;
			}

			const bool known = std::any_of(m_active.begin(), m_active.end(),
				[state](const ActiveClip& clip) { return clip.state == state; });
			if (!known)
			{
				m_active.push_back(ActiveClip{ state, snap ? m_desired[i].weight : 0.0f });
			}
		}

		const float step = fadeDuration > 0.0f ? deltaTime / fadeDuration : 1.0f;

		for (auto it = m_active.begin(); it != m_active.end();)
		{
			const WeightedAnimClip* desired = FindDesired(*it->state);
			const float target = desired ? desired->weight : 0.0f;
			if (desired)
			{
				it->rate = desired->rate;
			}

			const float delta = std::clamp(target - it->weight, -step, step);
			it->weight = std::clamp(it->weight + delta, 0.0f, 1.0f);

			// A clip that currently plays as an action or a spell loop belongs to that layer.
			if (it->state->GetLayer() == animation_layer::Base)
			{
				it->state->SetWeight(it->weight);
				it->state->SetEnabled(it->weight > 0.0f);
			}

			if (it->weight <= 0.0f && target <= 0.0f)
			{
				it = m_active.erase(it);
			}
			else
			{
				++it;
			}
		}
	}

	void LocomotionLayer::AdvanceTime(const float deltaTime) const
	{
		for (const ActiveClip& clip : m_active)
		{
			if (clip.state->IsEnabled() && clip.state->GetLayer() == animation_layer::Base)
			{
				clip.state->AddTime(deltaTime * clip.rate);
			}
		}
	}

	void LocomotionLayer::Reset()
	{
		m_active.clear();
		m_desiredCount = 0;
	}

	void LocomotionLayer::ValidateAgainst(const AnimationStateSet* set)
	{
		m_active.erase(std::remove_if(m_active.begin(), m_active.end(),
			[set](const ActiveClip& clip) { return !BelongsTo(clip.state, set); }), m_active.end());

		uint32 kept = 0;
		for (uint32 i = 0; i < m_desiredCount; ++i)
		{
			if (BelongsTo(m_desired[i].state, set))
			{
				m_desired[kept++] = m_desired[i];
			}
		}
		m_desiredCount = kept;
	}

	// ============================================================================
	// ActionLayer

	bool ActionLayer::IsBusyFirstHalf() const
	{
		if (!m_current || m_current->HasEnded())
		{
			return false;
		}

		const float length = m_current->GetLength();
		const float progress = length > 0.0f ? m_current->GetTimePosition() / length : 1.0f;
		return progress < 0.5f;
	}

	void ActionLayer::SetPending(AnimationState& state, const float rate)
	{
		m_pending.state = &state;
		m_pending.rate = rate;
		state.SetTimePosition(0.0f);
	}

	void ActionLayer::Start(AnimationState& state, const bool isPoseTransition, const float rate)
	{
		m_pending = {};

		if (m_current)
		{
			// Flush pending hit callbacks before evicting - the old animation's hit point passed.
			FlushHitCallbacks();
			BodyMask::Release(*m_current);
		}

		m_current = &state;
		m_currentRate = rate;
		m_currentIsPoseTransition = isPoseTransition;
		m_current->DestroyBlendMask();
		m_current->SetLayer(animation_layer::Action);
		m_current->SetEnabled(true);
		m_current->SetWeight(1.0f);
		m_current->SetTimePosition(0.0f);
	}

	void ActionLayer::AdvanceTime(const float deltaTime) const
	{
		if (m_current && m_current->IsEnabled())
		{
			m_current->AddTime(deltaTime * m_currentRate);
		}
	}

	void ActionLayer::Cancel()
	{
		if (m_current)
		{
			BodyMask::Release(*m_current);
		}
		m_current = nullptr;
		m_pending = {};
		m_currentIsPoseTransition = false;
		FlushHitCallbacks();
	}

	ActionLayer::PendingAction ActionLayer::Update(const float deltaTime, const float fadeDuration)
	{
		if (!m_current || !m_current->HasEnded())
		{
			return {};
		}

		// Fade the finished one-shot back out; the layers below show through in lockstep.
		const float step = fadeDuration > 0.0f ? deltaTime / fadeDuration : 1.0f;
		const float weight = m_current->GetWeight() - step;
		m_current->SetWeight(std::max(weight, 0.0f));

		if (weight > 0.0f)
		{
			return {};
		}

		BodyMask::Release(*m_current);
		m_current = nullptr;
		m_currentIsPoseTransition = false;

		// Flush any hit callbacks that never got a notify (animation had none).
		FlushHitCallbacks();

		const PendingAction pending = m_pending;
		m_pending = {};
		return pending;
	}

	bool ActionLayer::IsPlaying() const
	{
		return m_current != nullptr && m_current->GetWeight() > 0.0f;
	}

	void ActionLayer::FastForwardCurrent() const
	{
		if (m_current && m_current->IsEnabled() && !m_current->HasEnded())
		{
			m_current->SetTimePosition(m_current->GetLength());
		}
	}

	void ActionLayer::ApplyBodyMask(const BodyMask& mask, const float lowerBodyWeight) const
	{
		if (m_current)
		{
			mask.Apply(*m_current, animation_layer::Action, lowerBodyWeight);
		}
	}

	void ActionLayer::QueueHitCallback(std::function<void()> callback)
	{
		if (!m_current || m_current->HasEnded())
		{
			callback();
			return;
		}

		m_hitCallbacks.push_back(std::move(callback));
	}

	void ActionLayer::FlushHitCallbacks()
	{
		if (m_hitCallbacks.empty())
		{
			return;
		}

		std::vector<std::function<void()>> callbacks;
		std::swap(callbacks, m_hitCallbacks);
		for (const auto& callback : callbacks)
		{
			callback();
		}
	}

	void ActionLayer::Reset()
	{
		m_current = nullptr;
		m_pending = {};
		m_currentIsPoseTransition = false;
		m_hitCallbacks.clear();
	}

	void ActionLayer::ValidateAgainst(const AnimationStateSet* set)
	{
		if (m_current && !BelongsTo(m_current, set))
		{
			m_current = nullptr;
			m_currentIsPoseTransition = false;
		}
		if (m_pending.state && !BelongsTo(m_pending.state, set))
		{
			m_pending = {};
		}
	}

	// ============================================================================
	// SpellLoopLayer

	void SpellLoopLayer::Update(AnimationState* desired, const BodyMask& mask, const float lowerBodyWeight,
		const float deltaTime, const float fadeDuration)
	{
		// The action layer may have taken over one of our clips.
		std::erase_if(m_active, [](const AnimationState* state) { return state->GetLayer() != animation_layer::SpellLoop; });

		if (desired && desired->GetLayer() == animation_layer::Base)
		{
			desired->SetWeight(0.0f);
			desired->SetLayer(animation_layer::SpellLoop);
			m_active.push_back(desired);
		}

		const float step = fadeDuration > 0.0f ? deltaTime / fadeDuration : 1.0f;

		for (auto it = m_active.begin(); it != m_active.end();)
		{
			AnimationState& state = **it;
			state.SetWeight(std::clamp(state.GetWeight() + (&state == desired ? step : -step), 0.0f, 1.0f));

			if (&state != desired && state.GetWeight() <= 0.0f)
			{
				BodyMask::Release(state);
				it = m_active.erase(it);
				continue;
			}

			mask.Apply(state, animation_layer::SpellLoop, lowerBodyWeight);
			state.SetEnabled(true);
			++it;
		}
	}

	void SpellLoopLayer::AdvanceTime(const float deltaTime) const
	{
		for (AnimationState* state : m_active)
		{
			if (state->IsEnabled() && state->GetLayer() == animation_layer::SpellLoop)
			{
				state->AddTime(deltaTime);
			}
		}
	}

	void SpellLoopLayer::ValidateAgainst(const AnimationStateSet* set)
	{
		std::erase_if(m_active, [set](const AnimationState* state) { return !BelongsTo(state, set); });
	}

	// ============================================================================
	// PoseLayer

	void PoseLayer::SetSpellLoop(AnimationState* state)
	{
		m_lockedLoop = state;
	}

	void PoseLayer::SetPoseLoop(AnimationState& state)
	{
		m_poseLoop = &state;
		m_lockedLoop = &state;
	}

	void PoseLayer::ClearPoseLoop()
	{
		if (m_lockedLoop == m_poseLoop)
		{
			m_lockedLoop = nullptr;
		}
		m_poseLoop = nullptr;
	}

	void PoseLayer::EvictSpellLoop()
	{
		if (m_lockedLoop != m_poseLoop)
		{
			m_lockedLoop = nullptr;
		}
	}

	void PoseLayer::Reset()
	{
		m_lockedLoop = nullptr;
		m_poseLoop = nullptr;
	}

	void PoseLayer::ValidateAgainst(const AnimationStateSet* set)
	{
		if (m_lockedLoop && !BelongsTo(m_lockedLoop, set))
		{
			m_lockedLoop = nullptr;
		}
		if (m_poseLoop && !BelongsTo(m_poseLoop, set))
		{
			m_poseLoop = nullptr;
		}
	}

	// ============================================================================
	// FaceOverlayLayer

	void FaceOverlayLayer::SetMoodClip(AnimationState* state, const Entity* entity)
	{
		// Disable the previous mood layer (if any).
		if (m_state)
		{
			BodyMask::Release(*m_state);
		}
		m_state = nullptr;

		if (!state || !entity)
		{
			return;
		}

		const std::shared_ptr<SkeletonInstance> skeleton = entity->GetSkeleton();
		if (!skeleton)
		{
			return;
		}

		// Restrict the mood clip to face bones (name convention: "face_" prefix,
		// case-insensitive) so it can layer over whatever the body is doing. Without any
		// face bones the mood is a silent no-op.
		const uint16 boneCount = skeleton->GetNumBones();
		state->CreateBlendMask(boneCount, 0.0f);

		bool anyFaceBone = false;
		for (uint16 i = 0; i < boneCount; ++i)
		{
			const Bone* bone = skeleton->GetBone(i);
			if (!bone)
			{
				continue;
			}

			const String& name = bone->GetName();
			constexpr const char* facePrefix = "face_";
			constexpr size_t facePrefixLen = 5;
			if (name.size() >= facePrefixLen &&
				std::equal(name.begin(), name.begin() + facePrefixLen, facePrefix,
					[](const char a, const char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }))
			{
				state->SetBlendMaskEntry(bone->GetHandle(), 1.0f);
				anyFaceBone = true;
			}
		}

		if (!anyFaceBone)
		{
			state->DestroyBlendMask();
			return;
		}

		state->SetLayer(animation_layer::Face);
		state->SetLoop(true);
		state->SetPlayRate(1.0f);
		state->SetTimePosition(0.0f);
		state->SetWeight(1.0f);
		state->SetEnabled(true);
		m_state = state;
	}

	void FaceOverlayLayer::AdvanceTime(const float deltaTime) const
	{
		if (m_state && m_state->IsEnabled())
		{
			m_state->AddTime(deltaTime);
		}
	}

	void FaceOverlayLayer::Reset()
	{
		m_state = nullptr;
	}

	void FaceOverlayLayer::ValidateAgainst(const AnimationStateSet* set)
	{
		if (m_state && !BelongsTo(m_state, set))
		{
			m_state = nullptr;
		}
	}
}
