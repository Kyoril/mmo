-- Falls to the current place from the given height.
function FallFrom(height)
	local ground = GetPosY(Me())
	GM.Worldport(0, GetPosX(Me()), ground + height, GetPosZ(Me()), 0)
	Sleep(300)
	SetLandingHeight(ground)
	Jump()
end
