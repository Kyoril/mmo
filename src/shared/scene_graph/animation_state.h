#pragma once

#include "base/typedefs.h"
#include "base/macros.h"
#include "base/signal.h"

#include <vector>
#include <map>
#include <list>
#include <memory>

#include "math/clamp.h"

namespace mmo
{
	class AnimationStateSet;
	class Animation;
	class Skeleton;
	class AnimationNotify;

	class AnimationState
	{
	public:
		/// Signal emitted when an animation notify is triggered
	/// Parameters: (const AnimationNotify& notify, const String& animationName, const AnimationState& state)
	signal<void(const AnimationNotify&, const String&, const AnimationState&)> notifyTriggered;
	public:

		typedef std::vector<float> BoneBlendMask;

	public:
		AnimationState(String name, AnimationStateSet& parent, float timePos, float length, float weight = 1.0f, bool enabled = false);
        AnimationState(AnimationStateSet& parent, const AnimationState& rhs);

		/// Set the Animation object for notification triggering
		void SetAnimation(Animation* animation)
		{
			m_animation = animation;
		}

		/// Set the Skeleton object (for future use)
		void SetSkeleton(Skeleton* skeleton)
		{
			m_skeleton = skeleton;
		}

	public:
		/// Enables or disables notify-emission deferral for ALL animation states.
		///
		/// While enabled, crossing a notify during SetTimePosition/AddTime collects the
		/// notify instead of emitting the notifyTriggered signal (signals are main-thread-only,
		/// see docs/threading.md). This lets clip times advance on worker threads; the main
		/// thread then delivers the collected notifies via AnimationStateSet::FlushDeferredNotifies().
		///
		/// Must only be toggled from the main thread around a fork-join region. While deferral
		/// is active, each AnimationStateSet (and all of its states) must only be advanced by
		/// a single thread.
		static void SetNotifyDeferralEnabled(bool enabled);

		/// Returns whether notify-emission deferral is currently active.
		[[nodiscard]] static bool IsNotifyDeferralEnabled();

		/// Emits and clears all notifies collected while deferral was active.
		/// Must be called from the main thread with deferral disabled.
		void FlushDeferredNotifies();

	public:
        [[nodiscard]] const String& GetAnimationName() const { return m_animationName; }

        [[nodiscard]] float GetTimePosition() const { return m_timePos; }

		void SetTimePosition(float timePos);

        [[nodiscard]] float GetLength() const { return m_length; }

        void SetLength(const float length) { m_length = length; }

        [[nodiscard]] float GetWeight() const { return m_weight; }

        void SetWeight(float weight);

        void AddTime(float offset);

		[[nodiscard]] bool HasEnded() const { return m_timePos >= m_length && !m_loop; }

        [[nodiscard]] bool IsEnabled() const { return m_enabled; }

        void SetEnabled(bool enabled);

        bool operator==(const AnimationState& rhs) const;
        bool operator!=(const AnimationState& rhs) const;

        void SetPlayRate(const float playRate) { m_playRate = std::max(playRate, 0.0016f); }

        [[nodiscard]] float GetPlayRate() const { return m_playRate; }

        void SetLoop(const bool loop) { m_loop = loop; }

        [[nodiscard]] bool IsLoop() const { return m_loop; }

        void CopyStateFrom(const AnimationState& animState);

        [[nodiscard]] AnimationStateSet* GetParent() const { return m_parent; }

        void CreateBlendMask(size_t blendMaskSizeHint, float initialWeight = 1.0f);

        void DestroyBlendMask();

        void SetBlendMaskData(const float* blendMaskData);

        void SetBlendMask(const BoneBlendMask* blendMask);

        [[nodiscard]] const BoneBlendMask* GetBlendMask() const { return m_blendMask.get(); }

        [[nodiscard]] bool HasBlendMask() const { return m_blendMask != nullptr; }

        /// Set the weight for the bone identified by the given handle
        void SetBlendMaskEntry(uint16 boneHandle, float weight) const;

        /// Get the weight for the bone identified by the given handle
        [[nodiscard]] float GetBlendMaskEntry(const size_t boneHandle) const
        {
            ASSERT(m_blendMask && m_blendMask->size() > boneHandle);
            return (*m_blendMask)[boneHandle];
        }

		/// Bone handle meaning that a state has no anchor bone, see SetLayer.
		static constexpr uint16 NoAnchorBone = 0xffff;

		/// Puts the state on a layer. States on layer 0 (the default) are averaged with each other.
		/// A state on a higher layer covers everything below it, bone by bone: with weight 1 (times
		/// its blend mask) nothing of the lower layers is left on that bone.
		/// @param layer The layer, higher ones cover lower ones.
		/// @param anchorBone Optional bone at the root of the masked part of the body. It keeps the
		///	direction it has in this clip, no matter how the lower layers turn the bones above it
		///	(a sword swing stays aimed forward while the hips turn sideways for strafing).
		void SetLayer(uint8 layer, uint16 anchorBone = NoAnchorBone);

		/// Gets the layer of this state, 0 for the averaged base layer.
		[[nodiscard]] uint8 GetLayer() const { return m_layer; }

		/// Gets the handle of the anchor bone or NoAnchorBone, see SetLayer.
		[[nodiscard]] uint16 GetAnchorBone() const { return m_anchorBone; }

	protected:
		/// The blend mask (containing per bone weights)
		std::unique_ptr<BoneBlendMask> m_blendMask;

		String m_animationName;
		AnimationStateSet* m_parent;
		float m_timePos;
		float m_length;
		float m_weight;
        float m_playRate{ 1.0f };
		bool m_enabled;
		bool m_loop;
		uint8 m_layer{ 0 };
		uint16 m_anchorBone{ NoAnchorBone };

		/// Animation object for notification access
		Animation* m_animation{ nullptr };
		/// Skeleton object (for future use)
		Skeleton* m_skeleton{ nullptr };
		/// Last time position for tracking notify triggers
		float m_lastTimePos{ 0.0f };
		/// Indices of notifies that have been triggered in current animation loop
		std::vector<size_t> m_triggeredNotifies;
		/// Notifies collected while deferral was active, waiting for the main-thread flush.
		std::vector<const AnimationNotify*> m_pendingNotifies;

		/// While true, notify crossings are collected instead of emitted (see SetNotifyDeferralEnabled).
		static bool s_deferNotifies;
	};

    // A map of animation states
    typedef std::map<String, std::unique_ptr<AnimationState>> AnimationStateMap;
    // A list of enabled animation states
    typedef std::list<AnimationState*> EnabledAnimationStateList;


	class AnimationStateSet
	{
	public:
        AnimationStateSet();

        AnimationStateSet(const AnimationStateSet& rhs);

        ~AnimationStateSet();

	public:
        AnimationState* CreateAnimationState(const String& name, float timePos, float length, float weight = 1.0, bool enabled = false);

        [[nodiscard]] AnimationState* GetAnimationState(const String& name) const;

        [[nodiscard]] bool HasAnimationState(const String& name) const;

        void RemoveAnimationState(const String& name);

        void RemoveAllAnimationStates();

        void CopyMatchingState(AnimationStateSet* target) const;

        void NotifyDirty();

        [[nodiscard]] uint64 GetDirtyFrameNumber() const { return m_dirtyFrameNumber; }

        void NotifyAnimationStateEnabled(AnimationState* target, bool enabled);

        [[nodiscard]] bool HasEnabledAnimationState() const { return !m_enabledAnimationStates.empty(); }

        [[nodiscard]] const EnabledAnimationStateList& GetEnabledAnimationStates() const { return m_enabledAnimationStates; }

        /// Registers a state that collected its first deferred notify. Called by
        /// AnimationState while notify deferral is active (single thread per set).
        void RegisterPendingNotifyState(AnimationState* state);

        /// Emits and clears all notifies its states collected while deferral was active.
        /// Must be called from the main thread with deferral disabled. Handlers may
        /// remove states from this set mid-flush (removed states are skipped), but must
        /// not destroy the set itself — callers who allow that must pin its lifetime
        /// (see GameUnitC::FlushDeferredAnimationNotifies).
        void FlushDeferredNotifies();

    protected:
        unsigned long m_dirtyFrameNumber;
        AnimationStateMap m_animationStates;
        EnabledAnimationStateList m_enabledAnimationStates;
        /// States with collected deferred notifies, waiting for FlushDeferredNotifies().
        std::vector<AnimationState*> m_pendingNotifyStates;
	};
}
