# Poses ("Change Pose")

The emote "Change Pose" (id 12, `/pose`, `/changepose`) switches the pose of the current stand state: the default pose,
then every pose variant the character knows, then the default again. Each stand state has a selection of its own.

| Stand state | Default | Variants everybody knows |
|---|---|---|
| Standing | `Idle` | hand on the hip, arms crossed, hands behind the back |
| Sitting | `EmoteSitLoop01` | cross-legged, leaning back on the hands, hugging the knees, kneeling, one knee up, sideways on one hand |
| Lying | `EmoteSleepLoop01` | on the back, on the side with the head propped up, on the belly |

- **Data:** variants are emotes of type "Pose Variant" in the emote editor: stand state, `variantorder` (place in the
  cycle), clip, and for sitting and lying the clips for getting down and up. With the flag "default known" everybody
  has the pose, also existing characters (granted at login); without it, it is learned (quest, scroll) or left to
  creatures, like the chair poses of [the inns](inns.md). `emotes.data` has a copy in `data/client/ClientDB`.
- **Saved:** the server keeps the selections in the unit fields `IdlePoseEmote`, `SitPoseEmote` and `SleepPoseEmote`,
  which every player in sight receives, and in the columns `idle_pose`, `sit_pose` and `sleep_pose` of `characters`.
- **Standing:** a newly selected pose shows at once. After walking, fighting or another emote the character stands in
  the default pose for three seconds and then takes up the selected one (`IdlePoseTimer`).
- **Emote list:** variants are not listed, since only "Change Pose" selects them.
- **Clips:** `IdleSpecial01` to `03`, `SitGround` to `SitGround06` and `LieGround01` to `03` on `HumanMale` and
  `HumanFemale_V2`, which humans and elves use. The orc rig has no clips for sitting or lying at all, and none of these.
- **Tests:** `tools/tests/test_pose_variants.py` (poses and clips), `[idle_pose]` in `game_client_tests`,
  `e2e/scenarios/transfer_keeps_character.lua` (selections survive map changes and a logout).
