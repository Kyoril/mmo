-- e2e-own-character: bgs
-- e2e-timeout: 300
-- The Bergsee's glide lines on map 0, flown through the real server: two updraft columns lift the glider
-- above the place they serve (the north ledge's column to floating island 1, the tower island's column to
-- the tower's attic floor), and the glide from the notch reaches gorge shelf 1 high enough to circle down
-- onto it without being lifted away (the shelf's own column stands beside it, over the canyon).
-- The server validates every glide packet (speed, rise only with lift), so a finished flight with the bot
-- still connected means the bot's glide matched the server's model.

local GLIDER_ITEM = 181
local MAP = 0
local me = Me()

GM.AddItem(GLIDER_ITEM, 1)
Assert(WaitUntil(function() return GetItemCount(GLIDER_ITEM) > 0 end, 10000, "glider in the bags"), "GM.AddItem should give the glider")
EquipFromBackpack()
Assert(WaitUntil(function() return GetMaxVigor() > 0 end, 10000, "glider equipped"), "equipping the glider should grant a Vigor pool")

local function refill()
	GM.Heal()
	Assert(WaitUntil(function() return GetVigor() >= GetMaxVigor() end, 30000, "Vigor full"), "Vigor should refill on the ground")
end

-- Stand on (x, ground, z), jump and open the glider.
-- landing: the height the bot treats as ground for this flight (it has no ground query); default the start's.
local function launch(x, ground, z, landing)
	GM.Worldport(MAP, x, ground + 0.5, z, 0)
	Sleep(800)
	refill()
	SetLandingHeight(landing or ground)
	Assert(Jump(), "the bot should jump")
	Sleep(300)
	Assert(OpenGlider(), "the glider should open in the air")
	Assert(WaitUntil(function() return IsGliding() end, 1000, "gliding"), "the bot should glide")
end

-- Circle round a column's centre (as a player does) until the bot stops rising; returns the highest point.
local function climb(cx, cz, seconds)
	-- first into the column (a launch beside it glides there), then circle
	for _ = 1, 40 do
		local dx, dz = cx - GetPosX(me), cz - GetPosZ(me)
		local len = math.sqrt(dx * dx + dz * dz)
		if len < 3.0 or not IsGliding() then
			break
		end
		SetGlideDirection(dx / len, dz / len)
		Sleep(100)
	end
	local best, still, t = GetPosY(me), 0, 0
	while t < seconds * 1000 and IsGliding() do
		local dx, dz = cx - GetPosX(me), cz - GetPosZ(me)
		local len = math.sqrt(dx * dx + dz * dz)
		if len < 1.5 then
			SetGlideDirection(-dz + 0.01, dx + 0.01)      -- at the centre: turn sideways, keep circling
		else
			SetGlideDirection(dx / len, dz / len)
		end
		Sleep(200)
		t = t + 200
		local y = GetPosY(me)
		if y > best + 0.05 then
			best, still = y, 0
		else
			still = still + 200
			if still >= 1500 then
				break
			end
		end
	end
	return best
end

-- After a measured climb the bot is put back on the ground (it is not trying to land somewhere in particular).
local function backToGround(label, x, ground, z)
	if IsGliding() then
		CloseGlider()
	end
	GM.Worldport(MAP, x, ground + 0.5, z, 0)
	Sleep(800)
	Log(string.format("%s: back on the ground, Vigor %.1f", label, GetVigor()))
end

-- A glide that ends on a landing place: close the glider just above it and drop the last metres.
local function finish(label, landingHeight)
	if IsGliding() then
		CloseGlider()
	end
	SetLandingHeight(landingHeight)
	Assert(WaitUntilLanded(30), label .. ": the bot should land")
	Sleep(500)
	Log(string.format("%s: landed at %.2f, health %d / %d, Vigor %.1f", label, GetPosY(me), GetHealth(me), GetMaxHealth(me), GetVigor()))
end

-- 1. North ledge (100 m): updraft 30 lifts to 130 m; floating island 1 lies at 118 m, 36 m away.
launch(70.0, 100.0, -1195.0)
local top1 = climb(70.0, -1195.0, 12)
Log(string.format("north ledge column: highest %.2f m, Vigor %.1f", top1, GetVigor()))
Assert(top1 >= 120.0, string.format("updraft 30 should lift the glider above floating island 1 (118 m), got %.2f", top1))
backToGround("north ledge", 70.0, 100.0, -1195.0)

-- 2. Tower island: updraft 34 lifts to 140.5 m; the attic floor is at 130.5 m.
launch(54.0, 70.8, -1055.0)
local top2 = climb(54.0, -1055.0, 14)
Log(string.format("tower column: highest %.2f m, Vigor %.1f", top2, GetVigor()))
Assert(top2 >= 131.5, string.format("updraft 34 should lift the glider above the attic floor (130.5 m), got %.2f", top2))
backToGround("tower column", 54.0, 70.8, -1055.0)

-- Glide over the given waypoints (along the canyon, where the line is clear of the walls) towards a shelf;
-- returns the nearest approach to the shelf's centre and the height there.
local function glideTo(waypoints, sx, sz, releaseHeight)
	local nearest, heightThere, wp = 1e9, 0, 1
	for _ = 1, 250 do
		if not IsGliding() then
			break
		end
		local tx, tz = sx, sz
		if wp <= #waypoints then
			tx, tz = waypoints[wp][1], waypoints[wp][2]
			if math.sqrt((tx - GetPosX(me)) ^ 2 + (tz - GetPosZ(me)) ^ 2) < 4.0 then
				wp = wp + 1
			end
		end
		local dx, dz = sx - GetPosX(me), sz - GetPosZ(me)
		local d = math.sqrt(dx * dx + dz * dz)
		if releaseHeight and wp > #waypoints then
			-- close to the shelf and low: start circling down now (at 2.5 m/s sink the glider covers 4 m per metre)
			local drop = GetPosY(me) - releaseHeight
			if drop > 0 and d <= 4.0 * drop + 2.0 and d <= 8.0 then
				return d, GetPosY(me), true
			end
		end
		if d < nearest then
			nearest, heightThere = d, GetPosY(me)
		elseif wp > #waypoints and nearest < 30.0 and d > nearest + 3.0 then
			break                                       -- past the shelf
		end
		local cx, cz = tx - GetPosX(me), tz - GetPosZ(me)
		local cl = math.sqrt(cx * cx + cz * cz)
		if cl > 0.5 then
			SetGlideDirection(cx / cl, cz / cl)
		end
		Sleep(100)
	end
	return nearest, heightThere
end

-- Circle down onto a shelf as a player does, keeping the glider open until it touches down; asserts the landing.
local function orbitDown(label, sx, sz, height)
	SetLandingHeight(height)
	for _ = 1, 200 do
		if not IsGliding() then
			break
		end
		-- a tight orbit of about 3 m round the shelf's centre: mostly tangential, pulled in or out towards the orbit
		local dx, dz = sx - GetPosX(me), sz - GetPosZ(me)
		local d = math.max(math.sqrt(dx * dx + dz * dz), 0.01)
		local inward = math.max(-1.0, math.min(1.0, (d - 3.0) / 3.0))
		local tx, tz = -dz / d, dx / d
		SetGlideDirection(tx * (1.0 - math.abs(inward) * 0.5) + dx / d * inward, tz * (1.0 - math.abs(inward) * 0.5) + dz / d * inward)
		Sleep(100)
	end
	Assert(WaitUntilLanded(10), label .. ": the bot should land")
	Sleep(500)
	local lx, lz = GetPosX(me), GetPosZ(me)
	local off = math.sqrt((lx - sx) ^ 2 + (lz - sz) ^ 2)
	Log(string.format("%s: landed at (%.1f, %.2f, %.1f), %.1f m from its centre, health %d / %d, Vigor %.1f", label, lx, GetPosY(me), lz, off,
		GetHealth(me), GetMaxHealth(me), GetVigor()))
	Assert(off <= 7.5, label .. ": the bot should come down on the shelf (radius 7.5 m)")
	Assert(GetHealth(me) == GetMaxHealth(me), label .. ": the landing should not hurt")
end

-- Arrive over a shelf: close the glider when it is a few metres above (as the legs are laid out), otherwise
-- circle down; either way the landing must be on the shelf and unhurt.
local function landOn(label, sx, sz, height, nearest, heightThere, reached)
	if not reached then
		Assert(nearest <= 6.0, string.format("%s: the glide should pass over the shelf (nearest %.1f m)", label, nearest))
	end
	Assert(heightThere >= height + 1.5, string.format("%s: should arrive at least 1.5 m above the shelf (%.1f m), got %.2f", label, height, heightThere))
	orbitDown(label, sx, sz, height)      -- the glider stays open until it touches down
end

-- 3.-7. The long way down: notch -> shelf 1, then from every shelf a jump off its canyon edge into the column beside
-- it (strength 16), a climb, and a leg of 52-69 m to the next shelf, arriving about 3 m above it; the last leg ends
-- over the pond. Each leg passes bridges through the gap beside their middle pillar stack.
launch(105.0, 66.0, -915.0, 38.0)        -- the canyon falls away below the notch
local n, hThere = glideTo({ { 100.0, -890.0 }, { 122.0, -847.0 } }, 148.0, -835.0)   -- west of bridge 2's pillar, then past column 31
Log(string.format("notch -> shelf 1: nearest %.1f m at %.2f m, Vigor %.1f", n, hThere, GetVigor()))
landOn("shelf 1", 148.0, -835.0, 38.0, n, hThere)

local chain = {
	-- shelf: x, z, height; column: x, z; waypoints; next shelf: x, z, height
	{ "shelf 1 -> shelf 2", 148.0, -835.0, 38.0, 134.0, -829.0, { { 150.0, -797.0 } }, 162.0, -776.0, 33.0 },   -- east of bridge 1's pillar
	{ "shelf 2 -> shelf 3", 162.0, -776.0, 33.0, 148.0, -770.0, {}, 186.0, -712.0, 25.0 },
	{ "shelf 3 -> shelf 4", 186.0, -712.0, 25.0, 172.0, -706.0, {}, 197.0, -656.0, 24.0 },
}
for _, leg in ipairs(chain) do
	local label, sx, sz, sh, cx, cz, wps, nx, nz, nh = table.unpack(leg)
	-- The bot takes its ground height only at the jump, so it gets the next shelf's height now. Where that is
	-- nearly as high as the start, the few metres of glide to the column would already "land"; then the bot starts
	-- in the column at the shelf's height instead (the 14 m from the shelf edge cost about 1.5 s of glide).
	if sh - nh >= 4.5 then
		launch(sx, sh, sz, nh)
	else
		launch(cx, sh, cz, nh)
	end
	local top = climb(cx, cz, 12)
	Log(string.format("%s: column top %.2f m, Vigor %.1f", label, top, GetVigor()))
	local near, there, released = glideTo(wps, nx, nz, nh)
	Log(string.format("%s: %s %.1f m from the shelf at %.2f m, Vigor %.1f", label, released and "circling down" or "nearest", near, there, GetVigor()))
	landOn(label, nx, nz, nh, near, there, released)
end

-- Last leg: shelf 4 (24 m) has no column; a free glide from it reaches the pond (level 3 m) in the foothills.
launch(197.0, 24.0, -656.0, 3.0)
local nearPond, overPond = glideTo({}, 180.0, -598.0)
Log(string.format("shelf 4 -> pond: nearest %.1f m at %.2f m, Vigor %.1f", nearPond, overPond, GetVigor()))
Assert(nearPond <= 12.0, string.format("the last leg should reach the pond (nearest %.1f m)", nearPond))
Assert(overPond >= 4.5, string.format("the glider should reach the pond above the water (3 m), got %.2f", overPond))
backToGround("pond", 180.0, 3.0, -585.0)
