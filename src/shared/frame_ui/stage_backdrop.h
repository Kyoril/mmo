// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "frame.h"
#include "stage_projection.h"
#include "graphics/texture.h"

#include <array>
#include <memory>

namespace mmo
{
	/// @brief A spot where the model touches the ground, e.g. a foot.
	struct StageContact
	{
		/// World units to the right of the model, as the camera sees it.
		float x = 0.0f;

		/// World units behind the model, as the camera sees it.
		float depth = 0.0f;
	};

	/// @brief What a StageBackdrop needs to know about the model which stands in front of it.
	struct StageView
	{
		/// Where the model's camera is right now.
		StageCamera camera;

		/// Vertical field of view of the model's camera in radians.
		float fovY = 0.785398f;

		/// Scale of the model.
		float modelScale = 1.0f;

		/// Where the model touches the ground.
		std::array<StageContact, 2> contacts;

		/// Number of valid entries in contacts. Without any, the model is taken to stand at the origin.
		uint32 contactCount = 0;

		/// Whether there is a model at all. Without one there is no shadow either.
		bool hasModel = false;
	};

	/// @brief Implemented by frames which show a model a StageBackdrop can be put behind.
	class IStageViewSource
	{
	public:
		virtual ~IStageViewSource() = default;

	public:
		/// @brief Gets the view the frame is going to render its model with.
		[[nodiscard]] virtual StageView GetStageView() const = 0;
	};

	/// @brief Draws a painted backdrop as ground and wall around the model of another frame, seen by that
	///        frame's camera, plus a soft shadow on the ground below the model.
	///
	/// The view is read while rendering, after all frames were updated, so the backdrop never lags a
	/// frame behind the model. Properties:
	/// - ModelFrame: name of the frame which shows the model (an IStageViewSource).
	/// - Texture, Tint: the painting.
	/// - ReferenceDistance, ReferenceHeight: the model camera for which the painting shows undistorted.
	/// - AnchorU, AnchorV: the spot of the painting the model stands on.
	/// - WallV: the row of the painting where the ground meets the wall.
	/// - PaintingScale: height of the painting relative to this frame, seen by the reference camera.
	///   Beyond its left and right edge the painting continues mirrored.
	/// - SwayX, SwayY: a step of the camera to the right and upwards in world units which leaves the
	///   model's feet where they are, for a slow drift or a cursor parallax.
	/// - ShadowTexture, ShadowColor: the shadow. No texture, no shadow.
	/// - ShadowRadius: radius of the wide, soft shadow below the whole body, for a model of scale 1.
	/// - ContactRadius: radius of the darker shadow below each foot, for a model of scale 1.
	class StageBackdrop final : public Frame
	{
	public:
		static constexpr const char* Type = "StageBackdrop";

	public:
		explicit StageBackdrop(const std::string& type, const std::string& name);

	public:
		/// @copydoc Frame::Copy
		void Copy(Frame& other) override;

	protected:
		/// @copydoc Frame::DrawSelf
		void DrawSelf() override;

		/// @copydoc Frame::PopulateGeometryBuffer
		void PopulateGeometryBuffer() override;

	private:
		void OnTextureChanged(const Property& property);
		void OnShadowTextureChanged(const Property& property);
		void OnModelFrameChanged(const Property& property);
		void OnGeometryChanged(const Property& property);

		/// Reads the current view of the model frame, if there is one.
		void RefreshView();

		/// Adds a textured quad. The corners are given in the order top left, top right, bottom left, bottom right.
		void AppendQuad(const StagePoint (&corners)[4], float u0, float v0, float u1, float v1, uint32 color);

		void AppendPainting(const StageProjection& stage, const Rect& area, float paintingWidth, float paintingHeight, float left, float top, float wallY);

		void AppendShadow(const StageProjection& stage, const StageContact& center, float radius, float opacity);

	private:
		TexturePtr m_texture;
		TexturePtr m_shadowTexture;
		std::weak_ptr<Frame> m_modelFrame;
		StageView m_view;
		Rect m_viewRect;
	};
}
