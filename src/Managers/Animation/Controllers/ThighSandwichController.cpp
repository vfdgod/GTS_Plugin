#include "Managers/Animation/Controllers/ThighSandwichController.hpp"
#include "Managers/Damage/Utils/SizeDamageUtils.hpp"

#include "Managers/Animation/AnimationManager.hpp"


#include "Managers/Animation/Utils/AnimationUtils.hpp"
#include "Managers/Animation/Utils/AttachPoint.hpp"
#include "Managers/Animation/AnimationManager.hpp"

#include "Managers/GTSSizeManager.hpp"
#include "Magic/Effects/Common.hpp"

#include "Managers/AI/Thigh/ThighSandwichAI.hpp"
#include "Managers/Animation/Utils/TurnTowards.hpp"

#include "Utils/DeathReport.hpp"

using namespace GTS;


namespace {
	constexpr float MINIMUM_SANDWICH_DISTANCE = 70.0f;
	constexpr float SANDWICH_ANGLE = 60;
	constexpr float PI = std::numbers::pi_v<float>;

	const std::string rune_node = "GiantessRune";

	void CantThighSandwichPlayerMessage(Actor* giant, Actor* tiny, float sizedifference) {
		if (sizedifference < Action_Sandwich) {
			std::string message = std::format("Player is too big to be sandwiched: x{:.2f}/{:.2f}", sizedifference, Action_Sandwich);
			NotifyWithSound(tiny, message);
		}
	}

	void RestartTinyPhysics(Actor* giant, Actor* tiny) {
		EnableCollisions(tiny);
		SetBeingHeld(tiny, false);
		AllowToBeCrushed(tiny, true);
		PushActorAway(giant, tiny, 1.0f);
		ForceRagdoll(tiny, true);
		tiny->InitHavok(); 
	}

	void EnlargeRuneTask(Actor* a_Giant) {
		double Start = Time::WorldTimeElapsed();
		std::string name = std::format("ShrinkRune_{}", a_Giant->formID);
		ActorHandle gianthandle = a_Giant->CreateRefHandle();

		TaskManager::Run(name, [=](auto& progressData) {
			if (!gianthandle) {
				return false;
			}
			double Finish = Time::WorldTimeElapsed();
			auto giantref = gianthandle.get().get();
			if (!giantref) {
				return false;
			}
			auto node = find_node(giantref, rune_node);
			double timepassed = std::clamp(((Finish - Start) * GetAnimationSlowdown(giantref)) * 0.70, 0.01, 1.0);
			if (node) {
				node->local.scale = static_cast<float>(std::clamp(timepassed, 0.01, 1.0));
				update_node(node);
			}
			if (timepassed >= 0.98 || !AnimationVars::General::IsGTSBusy(giantref)) {
				return false; // end it
			}
			return true;
		});
	}

	void ShrinkRuneTask(Actor* a_Giant) {
		double Start = Time::WorldTimeElapsed();
		std::string name = std::format("ScaleRune_{}", a_Giant->formID);
		ActorHandle gianthandle = a_Giant->CreateRefHandle();
		TaskManager::Run(name, [=](auto& progressData) {
			if (!gianthandle) {
				return false;
			}
			double Finish = Time::WorldTimeElapsed();
			auto giantref = gianthandle.get().get();
			if (!giantref) {
				return false;
			}
			auto node = find_node(giantref, rune_node);
			double timepassed = std::clamp(((Finish - Start) * GetAnimationSlowdown(giantref)) * 0.80, 0.01, 9999.0);
			//log::info("Grow Rune task is running, timepassed: {}, AnimationSlowdown: {} ", timepassed, GetAnimationSlowdown(giantref));
			if (node) {
				node->local.scale = static_cast<float>(std::clamp(1.0 - timepassed, 0.005, 1.0));
				update_node(node);
			}
			if (!AnimationVars::General::IsGTSBusy(giantref)) {
				return false; // end it
			}
			return true;
		});
	}
}

namespace GTS {

	SandwichingData::SandwichingData(Actor* giant) : giant(giant? giant->CreateRefHandle() : ActorHandle()) {}

	void SandwichingData::AddTiny(Actor* tiny) {
		this->tinies.try_emplace(tiny->formID, tiny->CreateRefHandle());
	}

	std::vector<Actor*> SandwichingData::GetActors() {
		std::vector<Actor*> result;
		for (auto& actorref : this->tinies | std::views::values) {
			auto actor = actorref.get().get();
			if (actor) {
				result.push_back(actor);
			}
		}
		return result;
	}

	std::string ThighSandwichController::DebugName() {
		return "::ThighSandwichController";
	}

	void SandwichingData::MoveActors(bool move) {
		this->MoveTinies = move;
	}

	void SandwichingData::StartRuneTask(Actor* a_Giant, RuneTask Type) {
		switch (Type) {
			case RuneTask::kEnlarge:
				EnlargeRuneTask(a_Giant);
			break;
			case RuneTask::kShrink:
				ShrinkRuneTask(a_Giant);
			break;
		}
	}

	void SandwichingData::Update() {

		if (this->giant) {
			auto GiantRef = this->giant.get().get();
			bool MoveTinies = this->MoveTinies;

			if (!GiantRef) {
				return;
			}

			const bool AttachToR = Attachment_GetTargetNode(GiantRef) == AttachToNode::ObjectR;
			float giantScale = get_visual_scale(GiantRef);
			

			//If AI
			if ((!GiantRef->IsPlayerRef()) || (GiantRef->IsPlayerRef() && Config::Advanced.bPlayerAI)) {

				if (auto AITransientData = Transient::GetActorData(GiantRef)) {
					AITransientData->ActionTimer.UpdateDelta(Config::AI.ThighSandwich.fInterval);

					if (!State::Live()) return;

					auto controlled = GetPlayerOrControlled();
					if (controlled && controlled->IsPlayerRef() && AITransientData->ActionTimer.ShouldRunFrame()) {
						ThighSandwichAI_DecideAction(GiantRef, tinies.size() > 0);
					}
				}
			}

			for (auto tinyit = this->tinies.begin(); tinyit != this->tinies.end();) {

				if (!MoveTinies) {
					return;
				}

				auto tiny = tinyit->second.get().get();
				if (!tiny) {
					tinyit = this->tinies.erase(tinyit);
					continue;
				}

				Actor* tiny_is_actor = skyrim_cast<Actor*>(tiny);
				if (tiny_is_actor) {
					AttachToR ? AttachToObjectR(GiantRef, tiny_is_actor) : AttachToObjectA(GiantRef, tiny_is_actor);
					ShutUp(tiny_is_actor);
					FaceOpposite(GiantRef, tiny_is_actor);
				}

				const bool Escaped = IsEscapingInteraction(tiny);
				float tinyScale = get_visual_scale(tiny);
				float sizedifference = get_scale_difference(GiantRef, tiny, SizeType::VisualScale, true, false);
				float threshold = Action_Sandwich;
				bool removeTiny = false;
				bool triggerTinyDiedAnimation = false;

				if (GiantRef->IsDead() || (Escaped && this->Suffocate) || sizedifference < threshold || !AnimationVars::Action::IsThighSandwiching(GiantRef)) {
					Attachment_SetTargetNode(GiantRef, AttachToNode::None);
					RestartTinyPhysics(GiantRef, tiny);
					Cprint("{} slipped out of {} thighs", tiny->GetDisplayFullName(), GiantRef->GetDisplayFullName());
					removeTiny = true; // Disallow button abuses to keep tiny when on low scale
				}

				if (!removeTiny && this->Suffocate && CanDoDamage(GiantRef, tiny, false) && !AnimationVars::Action::IsThighGrinding(GiantRef)) {
					sizedifference = giantScale/tinyScale;

					float damage = Damage_ThighSandwich_DOT * BalanceSizeDamage(sizedifference) * TimeScale();
					damage *= this->SuffocateMult;
					
					float hp = GetAV(tiny, ActorValue::kHealth);
					InflictSizeDamage(GiantRef, tiny, damage);
					if (hp <= 0.0f || tiny->IsDead()) {
						ReportDeath(GiantRef, tiny, DamageSource::ThighSuffocated);
						Attachment_SetTargetNode(GiantRef, AttachToNode::None);
						RestartTinyPhysics(GiantRef, tiny);
						removeTiny = true;
						triggerTinyDiedAnimation = AnimationVars::Action::IsInSecondSandwichBranch(GiantRef);
					}
				}

				if (removeTiny) {
					tinyit = this->tinies.erase(tinyit);
					if (triggerTinyDiedAnimation && this->tinies.empty()) {
						AnimationManager::StartAnim("TinyDied", GiantRef);
					}
					continue;
				}

				++tinyit;
			}
		}
	}

	void ThighSandwichController::Update() {
		for (auto& SandwichData : this->data | std::views::values) {
			SandwichData.Update();
		}
	}

	std::vector<Actor*> ThighSandwichController::GetSandwichTargetsInFront(Actor* pred, std::size_t numberOfPrey) {
		// Get vore target for actor
		auto& sizemanager = SizeManager::GetSingleton();
		if (!CanDoActionBasedOnQuestProgress(pred, QuestAnimationType::kGrabAndSandwich)) {
			return {};
		}
		if (AnimationVars::General::IsGTSBusy(pred)) {
			return {};
		}
		if (!pred) {
			return {};
		}
		auto charController = pred->GetCharController();
		if (!charController) {
			return {};
		}

		auto preys = SelectTargetsInFront(pred, numberOfPrey, SANDWICH_ANGLE, numberOfPrey == 1 && NeedsFullActionTargetOrdering(pred), [pred, this](auto prey) {
			return this->CanSandwich(pred, prey);
		});

		if (numberOfPrey == 1) {
			return GetMaxActionableTinyCount(pred, preys);
		}

		return preys;
	}

	bool ThighSandwichController::CanSandwich(Actor* pred, Actor* prey) const {
		if (pred == prey) {
			return false;
		}

		if (prey->IsDead()) {
			return false;
		}

		if (IsBeingHeld(pred, prey)) {
			return false;
		}

		float pred_scale = get_visual_scale(pred);

		float sizedifference = get_scale_difference(pred, prey, SizeType::VisualScale, true, false);

		float MINIMUM_SANDWICH_SCALE = Action_Sandwich;

		float MINIMUM_DISTANCE = MINIMUM_SANDWICH_DISTANCE;

		if (TinyCalamityActionBoostActive(pred)) {
			MINIMUM_DISTANCE *= 1.75f;
		}

		float prey_distance = (pred->GetPosition() - prey->GetPosition()).Length();
		if (prey_distance <= (MINIMUM_DISTANCE * pred_scale) && sizedifference < MINIMUM_SANDWICH_SCALE) {
			if (pred->IsPlayerRef()) {
				std::string message = fmt::format("{} is too big to be smothered between thighs: x{:.2f}/{:.2f}", prey->GetDisplayFullName(), sizedifference, MINIMUM_SANDWICH_SCALE);
				shake_camera(pred, 0.45f, 0.30f);
				NotifyWithSound(pred, message);
			} else if (this->allow_message && prey->IsPlayerRef() && IsTeammate(pred)) {
				CantThighSandwichPlayerMessage(pred, prey, sizedifference);
			}
			return false;
		}
		if (prey_distance <= (MINIMUM_DISTANCE * pred_scale) && sizedifference > MINIMUM_SANDWICH_SCALE) {
			if ((!prey->IsPlayerRef() && IsEssential(pred, prey))) {
				return false;
			} else {
				return true;
			}
		} else {
			return false;
		}
	}

	void ThighSandwichController::StartSandwiching(Actor* pred, Actor* prey, bool dochecks) {
		auto& sandwiching = ThighSandwichController::GetSingleton();

		if (dochecks) {
			if (!sandwiching.CanSandwich(pred, prey)) {
				return;
			}
		}

		if (IsBeingHeld(pred, prey)) {
			return;
		}
		if (TinyCalamity_ShouldShrinkFirst(pred, prey, Action_Sandwich, 6.0f, 0.2f, 0.2f)) {
			return;
		}

		auto tranData = Transient::GetActorData(pred);
		if (tranData) {
			if (std::find(tranData->toSandwich.begin(),tranData->toSandwich.end(),prey) == tranData->toSandwich.end()) {
				tranData->toSandwich.push_back(prey);
				logger::info("Adding {} to data", prey->GetDisplayFullName());
			}
		}

		AnimationManager::StartAnim("ThighEnter", pred);
	}

	void ThighSandwichController::Reset() {
		this->data.clear();
	}

	void SandwichingData::ReleaseAll() {
		this->tinies.clear();
		this->MoveTinies = false;
	}

	void ThighSandwichController::ResetActor(Actor* actor) {
		std::unique_lock lock(_lock);
		if (actor) {
			this->data.erase(actor->formID);
		}
	}

	void SandwichingData::Remove(Actor* tiny) {
		this->tinies.erase(tiny->formID);
	}

	void SandwichingData::EnableSuffocate(bool enable) {
		this->Suffocate = enable;
	}
	void SandwichingData::SetSuffocateMult(float mult) {
		this->SuffocateMult = mult;
	}

	SandwichingData& ThighSandwichController::GetSandwichingData(Actor* giant) {
		// Create it now if not there yet
		this->data.try_emplace(giant->formID, giant);
		return this->data.at(giant->formID);
	}

	void ThighSandwichController::AllowMessage(bool allow) {
		this->allow_message = allow;
	}
}
