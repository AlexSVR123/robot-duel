// Factory fittings in torso space (metres). No added armour HP; substantial guards take hits on the existing torso.
// The military paint keeps the team's hue; recognition comes from the panel layout and silhouette.
#pragma once
#include "RobotCoreShapes.h"

namespace RDHull
{
	struct Profile
	{
		const char* Id; double Cheek, Slope, Pack, Sensor, Stripe; int Fans; bool Predator;
	};
	inline const Profile& Of(const std::string& Id)
	{
		static const Profile All[] = {
			{"scout", .11, 26, .10, .13, .045, 1, false},
			{"panther", .19, 32, .13, .10, .075, 1, true},
			{"brawler", .26, 18, .19, .18, .095, 2, false},
			{"juggernaut", .31, 12, .24, .21, .12, 2, false},
			{"raider", .17, 28, .15, .11, .06, 1, true},
			{"titan", .34, 14, .28, .25, .14, 2, false},
			{"specter", .12, 38, .11, .09, .04, 1, true},
			{"hornet", .16, 35, .13, .16, .055, 1, true},
			{"warden", .29, 16, .22, .22, .105, 2, false},
			{"corvid", .12, 30, .10, .10, .04, 1, true},
			{"anvil", .22, 14, .16, .16, .08, 2, false},
			{"heron", .10, 34, .11, .12, .04, 1, false},
			{"aegis", .20, 20, .13, .15, .065, 2, false}
		};
		for (const Profile& P : All) if (Id == P.Id) return P;
		return All[0];
	}

	/** Schmitt trigger prevents rapid on/off chatter around a temperature threshold. This only animates
	 *  cooling hardware: it never changes the robot's thermal budget or cooling rate. */
	struct Cooling
	{
		bool Running = false;
		double Speed = 0, Angle = 0;
		void Step(double Heat01, double AmbientC, bool Operational, double Dt)
		{
			if (!(Dt > 0) || !std::isfinite(Dt)) return;
			Dt = (std::min)(Dt, .1);
			Heat01 = std::isfinite(Heat01) ? (std::max)(0., (std::min)(1., Heat01)) : 0.;
			const double Ambient = (std::max)(-.65, (std::min)(1., (AmbientC - 18.) / 40.));
			const double Load = (std::max)(0., (std::min)(1., Heat01 + Ambient * .20));
			if (!Operational) Running = false;
			else if (Load >= .43) Running = true;
			else if (Load <= .25) Running = false;
			const double Target = Running ? .28 + .72 * Load : 0.;
			Speed += (Target - Speed) * (1. - std::exp(-Dt / (Target > Speed ? .65 : 1.4)));
			if (Speed < .001) Speed = 0.;
			Angle = std::fmod(Angle + Speed * 6000. * Dt, 360.); // rated 1000 rpm
		}
	};

	struct Design
	{
		RDCore::Kit Paint, Rubber, Steel, Marks, Optics, Rotor;
		std::vector<RDCore::V3> Fans, Lamps;
	};

	inline Design Build(const std::string& Id, double W, double H, double D)
	{
		using namespace RDCore;
		Design Out;
		const Profile& P = Of(Id);
		Kit &Paint = Out.Paint, &Dark = Out.Rubber, &Steel = Out.Steel, &Marks = Out.Marks, &Eye = Out.Optics;
		Paint.bCollide = true; // prominent protective housings use the existing torso's hit zone
		Dark.bCollide = Steel.bCollide = Marks.bCollide = Eye.bCollide = false;
		const bool Sculpted = IsSculpted(Id);
		// The nine older frames gain separate bevelled shoulder cheeks, rather than a scaled box facade.
		// Keep the destructible front plate grid exposed, and leave the arm pivots outside this envelope.
		if (!Sculpted)
		{
			for (int S : {-1, 1})
			{
				const double Side = double(S);
				Paint.F = Frame::At(D * .12, Side * W * .43, H * .80) * Frame::Yaw(-Side * P.Slope);
				Paint.Block(V3(), V3(D * .40, W * .105, H * .19), .045, .48, .66, -.06);
				Dark.F = Paint.F;
				Dark.Block(V3(-.035, 0, -.018), V3(D * .40, W * .105 + .012, H * .19 + .012), .025, .48, .66, -.06);
				Paint.F = Dark.F = Frame();
				// Low prow jaws leave the central grid and cockpit glazing readable.
				Paint.F = Frame::At(D * .47, Side * W * .38, H * .18) * Frame::Yaw(-Side * P.Slope) * Frame::Pitch(-12);
				Paint.Block(V3(), V3(P.Cheek, W * .12, H * .12), .035, .38, .70, -.03);
				Paint.F = Frame();
				// Service hatch at the rear flank: gasket, raised cover, captive hex-head bolts.
				const Frame Hatch = Frame::At(-D * .26, Side * (W * .5 + .025), H * .49) * Frame::Yaw(Side * 90.);
				Dark.F = Paint.F = Steel.F = Hatch;
				Dark.Block(V3(), V3(.021, D * .16 + .018, H * .20 + .018), .012);
				Paint.Block(V3(.021, 0, 0), V3(.025, D * .16, H * .20), .018, .92, .96);
				for (int J = 0; J < 4; ++J)
				{
					const double Y = (J & 1 ? 1 : -1) * D * .13, Z = (J & 2 ? 1 : -1) * H * .16;
					Steel.Tube(V3(.04, Y, Z), V3(.062, Y, Z), .021, .018, 6, true, false);
				}
				Dark.F = Paint.F = Steel.F = Frame();
				// Layered military identification: predatory claw slashes or inset unit bars.
				Marks.F = Frame::At(D * .03, Side * (W * .5 + .075), H * .52) * Frame::Yaw(Side * 90.);
				for (int J = 0; J < (P.Predator ? 3 : 2); ++J)
				{
					Marks.F = Frame::At(D * .03, Side * (W * .5 + .075), H * .52) * Frame::Yaw(Side * 90.) * Frame::At(0, (J - 1) * .12, 0) * Frame::Roll(P.Predator ? -25. : 0.);
					Marks.Block(V3(), V3(.007, P.Stripe * .38, H * .12), .004, .72, .9);
				}
				Marks.F = Frame();
				// Armoured optical apertures, set below and outboard of the cockpit eye line.
				const V3 Sensor(D * .5 + .065, Side * W * .30, H * .82);
				Dark.Block(Sensor, V3(.065, P.Sensor, .075), .022, .88, .75);
				Steel.Tube(Sensor + V3(.053, 0, 0), Sensor + V3(.084, 0, 0), .052, .049, 16);
				Eye.Tube(Sensor + V3(.084, 0, 0), Sensor + V3(.087, 0, 0), .038, .038, 16);
				// A guarded, routed cable stays behind the shoulder sweep, above the hip.
				Dark.Hose({V3(-D * .42, Side * W * .35, H * .82), V3(-D * .54, Side * W * .40, H * .64), V3(-D * .53, Side * W * .32, H * .34)}, .026);
				for (double Z : {.36, .62, .80}) Steel.Block(V3(-D * .54, Side * W * .36, H * Z), V3(.027, .075, .023), .01);
			}
		}
		// Reconnaissance and patrol frames carry working lamps; stealth/heavy frames do not all grow eyes.
		if (Id=="scout"||Id=="warden"||Id=="raider")
		{
			for(int I=0;I<(Id=="raider"?1:2);++I)
			{
				const double Side=I?1.:-1.;
				const V3 C(D*.5+.095,Side*W*(Id=="warden"?.36:.31),H*(Id=="scout"?.44:.40));
				Paint.Block(C,V3(.075,.105,.09),.025,.78,.80);
				Dark.Tube(C+V3(.055,0,0),C+V3(.085,0,0),.071,.066,16);
				Eye.Tube(C+V3(.084,0,0),C+V3(.088,0,0),.053,.053,16);
				Steel.Tube(C+V3(.089,-.058,-.040),C+V3(.089,.058,.040),.008,.008,6);
				Out.Lamps.push_back(C+V3(.092,0,0));
			}
		}
		// Role-specific equipment is part of each frame's factory silhouette, not a random dressing pass.
		if (Id == "scout")
		{
			Steel.Tube(V3(-D*.28,-W*.25,H*.84),V3(-D*.28,-W*.25,H+.20),.022,.014,10);
			Dark.Block(V3(-D*.28,-W*.25,H+.20),V3(.085,.16,.055),.025,.70,.85);
			Eye.Block(V3(-D*.19,-W*.25,H+.20),V3(.006,.11,.020),.004);
		}
		else if (Id == "panther")
		{
			for (int S : {-1,1})
			{
				Paint.F=Frame::At(D*.28,S*W*.39,H*.94)*Frame::Yaw(-S*24.);
				Paint.Block(V3(),V3(D*.28,.09,.055),.025,.20,.55);
				Paint.F=Frame();
				Marks.Hose({V3(D*.47,S*W*.36,H*.30),V3(D*.51,S*W*.30,H*.24),V3(D*.50,S*W*.25,H*.17)},.016,6);
			}
		}
		else if (Id == "brawler")
		{
			// Close-combat ram below the tile grid, with replaceable impact shoes.
			Paint.Block(V3(D*.51,0,H*.11),V3(.17,W*.33,.11),.045,.90,.75);
			for(int S:{-1,1})Steel.Block(V3(D*.68,S*W*.24,H*.11),V3(.027,.13,.075),.018,.6,.8);
		}
		else if (Id == "juggernaut")
		{
			for(int S:{-1,1})
			{
				Paint.F=Frame::At(-D*.02,S*W*.41,H*.92)*Frame::Pitch(-7.);
				Paint.Block(V3(),V3(D*.44,.12,.12),.035,.75,.85);Paint.F=Frame();
				for(int J=0;J<4;++J)Steel.Tube(V3(-D*.30+J*D*.18,S*W*.46,H*.91),V3(-D*.30+J*D*.18,S*W*.46,H*1.01),.022,.022,6);
			}
		}
		else if (Id == "raider")
		{
			// Offset comms/ECM pack, and a compact serrated unit chevron.
			Dark.Block(V3(-D*.27,W*.29,H+.045),V3(.17,.13,.08),.025,.72,.8);
			Steel.Tube(V3(-D*.32,W*.28,H+.08),V3(-D*.36,W*.28,H+.28),.018,.009,10);
			for(int S:{-1,1})Marks.Hose({V3(D*.56,S*W*.31,H*.17),V3(D*.57,S*W*.23,H*.13),V3(D*.56,S*W*.15,H*.17)},.014,6);
		}
		else if (Id == "titan")
		{
			for(int S:{-1,1})
			{
				Paint.Block(V3(-D*.31,S*W*.25,H+.035),V3(.24,.17,.085),.035,.8,.8);
				Dark.Tube(V3(-D*.33,S*W*.25,H+.05),V3(-D*.33,S*W*.25,H+.21),.085,.075,16);
				Steel.Tube(V3(-D*.33,S*W*.25,H+.20),V3(-D*.33,S*W*.25,H+.23),.095,.095,16);
			}
		}
		else if (Id == "specter")
		{
			// Low-observable flush sensor rake: no exposed mast or bright light bar.
			for(int S:{-1,1})
			{
				Dark.F=Frame::At(-D*.22,S*W*.43,H*.94)*Frame::Yaw(S*22.);
				Dark.Block(V3(),V3(.25,.07,.045),.025,.15,.55);Dark.F=Frame();
				Steel.Hose({V3(-D*.36,S*W*.43,H*.80),V3(-D*.26,S*W*.45,H*.84),V3(-D*.12,S*W*.44,H*.85)},.012,6);
			}
		}
		else if (Id == "hornet")
		{
			for(int S:{-1,1})
			{
				Steel.Tube(V3(-D*.20,S*W*.29,H*.95),V3(-D*.12,S*W*.29,H+.18),.016,.010,10);
				Dark.Block(V3(-D*.12,S*W*.29,H+.18),V3(.075,.045,.045),.014,.65,.85);
				Eye.Tube(V3(-D*.04,S*W*.29,H+.18),V3(-D*.035,S*W*.29,H+.18),.028,.028,12);
			}
		}
		else if (Id == "warden")
		{
			// Armoured observation bar and bolted return lips for the defensive frame.
			Paint.Block(V3(D*.29,0,H*.96),V3(.19,W*.29,.10),.035,.62,.75);
			for(int I=-1;I<=1;++I)
			{
				Dark.Block(V3(D*.48,I*W*.15,H*.96),V3(.035,.085,.055),.016);
				Eye.Tube(V3(D*.515,I*W*.15,H*.96),V3(D*.52,I*W*.15,H*.96),.035,.035,12);
			}
		}
		// Visible stand-off protection matches the architecture seen from the pilot seat. These are
		// real narrow bars/rims on the torso guard hit zone, not an invisible sheet across the view.
		if(Id=="titan"||Id=="juggernaut"||Id=="warden")
		{
			const double X=D*.475+.075, Z=H*1.12, Y=W*.21, HalfZ=H*.155;
			if(Id=="titan")
			{
				// A heavy collar with an offset split-view mullion, open on either side.
				Paint.Block(V3(X,W*.065,Z),V3(.027,.027,HalfZ),.012);
				for(int S:{-1,1})Paint.Block(V3(X*.98,S*Y,Z),V3(.035,.035,HalfZ),.018);
				Paint.Block(V3(X,0,Z+HalfZ),V3(.045,Y+.035,.035),.018,.9,.9);
			}
			else if(Id=="juggernaut")
			{
				// Outboard blast slats shield one corner while the main centre aperture stays open.
				for(int J=0;J<3;++J)
				{
					Paint.F=Frame::At(X+.045,W*.16,Z+HalfZ*(.62-J*.5))*Frame::Yaw(-18.);
					Paint.Block(V3(),V3(.030,W*.083,.021),.010,.8,.8);
				}
				Paint.F=Frame();
				Paint.Block(V3(X+.005,W*.245,Z),V3(.045,.028,HalfZ*.94),.015);
			}
			else
			{
				for(int S:{-1,1})Paint.Block(V3(X,S*Y,Z),V3(.025,.027,HalfZ),.012);
				Paint.Block(V3(X,0,Z+HalfZ),V3(.040,Y+.035,.032),.016);
				Paint.Block(V3(X,0,Z-HalfZ),V3(.022,Y,.020),.009);
			}
		}
		if(Id=="aegis")
		{
			// The sculpted sensor head already has a brow; three small returning lames deepen it.
			for(int J=0;J<3;++J)
			{
				Paint.F=Frame::At(1.08+J*.025,0,2.49+J*.05)*Frame::Pitch(-8.);
				Paint.Block(V3(),V3(.16,.39-J*.025,.018),.010,.80,.80);
			}
			Paint.F=Frame();
		}
		// Cooling cartridge: distinct depth and fan count for each frame. Bespoke cores retain their silhouette.
		const double Back = -D * .5 - P.Pack, FanZ = H * .53;
		const double FanR = (std::min)(.24, (std::min)(H * .15, W * .19));
		Paint.Block(V3(-D * .5 - P.Pack * .34, 0, FanZ), V3(P.Pack * .75, W * .34, H * .25), .035, .9, .9);
		Dark.Block(V3(Back - .018, 0, FanZ), V3(.026, W * .31, H * .21), .018);
		for(int S:{-1,1})Marks.Block(V3(Back-.047,S*W*.285,FanZ-H*.15),V3(.005,.018,H*.045),.003);
		for (int F = 0; F < P.Fans; ++F)
		{
			const V3 C(Back - .07, P.Fans == 1 ? 0. : (F ? 1. : -1.) * W * .17, FanZ);
			Out.Fans.push_back(C);
			// A ring built from bars leaves an open throat; solid disks would conceal the blades.
			for (int N = 0; N < 24; ++N)
			{
				const double A = RdTau * N / 24., B = RdTau * (N + 1) / 24.;
				Steel.Tube(C + V3(-.012, std::cos(A) * FanR, std::sin(A) * FanR), C + V3(-.012, std::cos(B) * FanR, std::sin(B) * FanR), .017, .017, 6);
			}
			// Protective grille is in front of the rotor and has real gaps.
			for (int J = -2; J <= 2; ++J)
			{
				const double Y = J * FanR * .28, Z = std::sqrt(FanR * FanR - Y * Y) * .94;
				Steel.Tube(C + V3(-.043, Y, -Z), C + V3(-.043, Y, Z), .008, .008, 6);
			}
		}
		// Radiator fins and recessed seal rails, upper service handles and paired drain nipples.
		for (int N = 0; N < 9; ++N)
			Steel.Block(V3(Back - .038, (N - 4) * W * .061, FanZ + H * .185), V3(.023, .010, H * .045), .007);
		for (int S : {-1, 1})
		{
			Steel.Hose({V3(-D * .45, S * W * .26, H * .84), V3(-D * .52, S * W * .26, H * .90), V3(-D * .60, S * W * .26, H * .84)}, .023);
			Dark.Tube(V3(Back, S * W * .26, H * .30), V3(Back - .075, S * W * .26, H * .30), .027, .024, 10);
		}
		// One reusable rotor, modelled in an X-normal plane, placed behind its protective grille.
		Out.Rotor.bCollide = false;
		Out.Rotor.Tube(V3(-.012, 0, 0), V3(.025, 0, 0), FanR * .22, FanR * .18, 16);
		for (int N = 0; N < 7; ++N)
		{
			Out.Rotor.F = Frame::Roll(N * 360. / 7.);
			Out.Rotor.Block(V3(.012, FanR * .53, 0), V3(.012, FanR * .38, FanR * .13), .008, .65, .65);
		}
		return Out;
	}
}
