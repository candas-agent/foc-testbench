// Banc de test : moteur 5065 + carte Phoque (encodeur SC60228 au dos)
// Toutes les cotes en mm. Ouvrir dans OpenSCAD, choisir la pièce avec "piece",
// F6 puis exporter en STL.
//
// Repère : axe moteur = Z. z = 0 = face avant du moteur (face des trous M4).
// Le moteur s'étend vers les z négatifs jusqu'au bout de l'arbre arrière.

/* [Pièce à afficher] */
piece = "tout"; // ["tout", "cadre", "plaque_arriere", "porte_aimant", "cale"]
// Les pièces seules sortent dans leur orientation d'impression (sans support).

/* [Moteur] */
motor_len      = 62;   // face avant -> bout de l'arbre arrière
can_d          = 50;   // diamètre de la cloche
can_clear      = 3;    // jeu radial autour de la cloche (elle tourne !)
bolt_circle_d  = 30;   // trous opposés
bolt_d         = 4.4;  // M4 passage
bolt_head_d    = 8;    // M4 tête fraisée : diamètre de tête (ISO 10642 : 8, à mesurer)
bolt_csk_ang   = 90;   // angle de la fraisure (90° ISO)
bolt_angle     = 45;   // rotation du motif de trous (ajuster si besoin)
front_hole_d   = 18;   // passage du moyeu / arbre avant (à mesurer ; laisser >= 1.5 mm
                       // de paroi avec les fraisures M4, voir assert)
can_len        = 59;   // face avant -> face arrière de la cloche
boss_d         = 14;   // partie centrale qui dépasse à l'arrière (centrage)
rotor_bc_d     = 20;   // cercle des 4 vis M3 de la cloche (trous opposés)
rotor_bolt_n   = 4;
rotor_bolt_ang = 0;    // rotation du motif (aligner sur la cloche)

/* [Aimant et capteur] */
mag_d          = 6;    // aimant diamétral
mag_h          = 3;
mag_clear      = 0.15; // jeu du logement
cup_floor      = 1.5;  // fond entre bout d'arbre et aimant
cup_od         = 30;   // diamètre du disque porte-aimant
m3_d           = 3.4;
m3_head_d      = 6;    // M3 tête fraisée : diamètre de tête (ISO 10642 : 6, à mesurer)
m3_csk_ang     = 90;   // angle de la fraisure
clamp_t        = 3;    // épaisseur pleine sous le cône de la tête
air_gap        = 1.5;  // aimant -> surface du SC60228 (vérifier datasheet)
chip_h         = 1.0;  // épaisseur du boîtier du capteur
comp_h_max     = chip_h; // seul le SC60228 est sur la face capteur de la Phoque

/* [Carte Phoque] */
board_hole_sq  = 43;   // trous M3 en carré
post_d         = 8.5;
post_hole_d    = 4.0;  // insert laiton M3 (l'alimentation passe par ces trous : pas de vis
                       // autotaraudeuse dans le plastique, elle flue sous la cosse)

/* [Bâti] */
plate          = 76;   // côté des plaques avant/arrière
front_t        = 5;
rear_t         = 3;
rear_open_d    = 36;   // ouverture arrière (laisse passer les composants au dos de la carte)
arm_w          = 8;
axis_h         = 45;   // hauteur de l'axe au-dessus de la table
base_t         = 5;
slot_w         = 5.5;  // fentes de bridage
joint_hole_d   = 4.0;  // assemblage plaque arrière -> bras : insert laiton M3 dans le bout des bras
joint_depth    = 6;    // profondeur du trou d'insert

$fn = 64;

// ---- cotes dérivées ----
boss_h       = motor_len - can_len;                 // dépassement central (~3 mm)
recess_h     = boss_h + 0.3;
cup_h        = recess_h + cup_floor + mag_h;
mag_face_z   = -can_len - cup_h;                    // face arrière de l'aimant
chip_top_z   = mag_face_z - air_gap;
board_z      = chip_top_z - chip_h;                 // face "capteur" du PCB
rear_front_z = -can_len - 3;                        // face avant plaque arrière, 3 mm derrière la cloche
rear_back_z  = rear_front_z - rear_t;
post_h       = rear_back_z - board_z;               // longueur des plots
arm_off      = plate/2 - arm_w/2;
bolt_csk_h   = (bolt_head_d - bolt_d) / 2 / tan(bolt_csk_ang / 2);
m3_csk_h     = (m3_head_d - m3_d) / 2 / tan(m3_csk_ang / 2);
front_wall   = bolt_circle_d/2 - bolt_head_d/2 - front_hole_d/2;  // paroi fraisure M4 / trou central
disc_gap     = mag_face_z - board_z;                // disque tournant -> face capteur du PCB

assert(m3_csk_h < rear_t - 0.8, "Plaque arrière trop fine pour les fraisures M3");
assert(joint_hole_d + 3 <= arm_w, "Bras trop fins pour les inserts");
assert(arm_off + m3_head_d/2 > board_hole_sq/2 + post_d/2 + 1, "Têtes de vis des bras sur les plots");
assert(clamp_t + m3_csk_h + 0.4 <= cup_h, "Disque trop fin pour les têtes M3 fraisées");
assert(rear_open_d > cup_od + 4, "Ouverture arrière trop petite pour le porte-aimant");
assert(post_h >= 1, str("Plots trop courts (", post_h, " mm) : augmenter air_gap ou réduire rear_t"));
assert(arm_off - arm_w/2 > (can_d/2 + can_clear) / sqrt(2),
       "Les bras touchent la cloche : augmenter 'plate'");
assert(front_wall >= 1.5, str("Fraisures M4 trop près du trou central (paroi ", front_wall,
       " mm) : réduire front_hole_d"));
assert(bolt_csk_h < front_t - 1, "Plaque avant trop fine pour la fraisure M4");
assert(disc_gap > comp_h_max + 0.5, str("Le disque porte-aimant est trop près du capteur (jeu ", disc_gap,
       " mm) : augmenter air_gap"));
echo(str("Vis M3 porte-aimant : +", clamp_t + m3_csk_h, " mm par rapport aux vis d'origine"));
echo(str("Jeu disque -> PCB = ", disc_gap, " mm ; paroi trou central = ", front_wall, " mm"));
echo(str("Longueur des plots = ", post_h, " mm ; PCB à z = ", board_z));

// Cadre : plaque avant + 4 bras + semelle. Imprimé plaque avant sur le plateau.
module cadre() {
    difference() {
        union() {
            // plaque avant (le moteur se visse derrière)
            translate([-plate/2, -axis_h, 0]) cube([plate, plate/2 + axis_h, front_t]);
            // 4 bras
            for (x = [-1, 1], y = [-1, 1])
                translate([x*arm_off - arm_w/2, y*arm_off - arm_w/2, rear_front_z])
                    cube([arm_w, arm_w, front_t - rear_front_z]);
            // semelle
            translate([-plate/2, -axis_h, rear_front_z]) cube([plate, base_t, front_t - rear_front_z]);
        }
        // passage moyeu avant
        translate([0, 0, -1]) cylinder(d = front_hole_d, h = front_t + 2);
        // trous M4 + fraisures côté avant
        for (a = [0:90:270]) rotate([0, 0, a + bolt_angle])
            translate([bolt_circle_d/2, 0, 0]) {
                translate([0, 0, -1]) cylinder(d = bolt_d, h = front_t + 2);
                translate([0, 0, front_t - bolt_csk_h]) fraisure(bolt_d, bolt_head_d, bolt_csk_h);
            }
        // inserts M3 au bout des bras (assemblage plaque arrière)
        for (x = [-1, 1], y = [-1, 1])
            translate([x*arm_off, y*arm_off, rear_front_z - 1]) cylinder(d = joint_hole_d, h = joint_depth + 1);
        // fentes de bridage dans la semelle
        for (x = [-1, 1])
            translate([x*(plate/2 - 10), -axis_h - 1, rear_front_z + 9])
                hull() for (dz = [0, front_t - rear_front_z - 18])
                    translate([0, 0, dz]) rotate([-90, 0, 0]) cylinder(d = slot_w, h = base_t + 2);
    }
}

// Plaque arrière + plots de la carte, vissée sur les bras (4 vis M3 tête fraisée).
// Imprimée face "moteur" sur le plateau, plots vers le haut.
module plaque_arriere() {
    difference() {
        union() {
            translate([-plate/2, -axis_h, rear_back_z]) cube([plate, plate/2 + axis_h, rear_t]);
            for (x = [-1, 1], y = [-1, 1])
                translate([x*board_hole_sq/2, y*board_hole_sq/2, board_z])
                    cylinder(d = post_d, h = post_h + 0.01);
        }
        // ouverture centrale (porte-aimant + vue)
        translate([0, 0, rear_back_z - 1]) cylinder(d = rear_open_d, h = rear_t + 2);
        // trous des plots (inserts)
        for (x = [-1, 1], y = [-1, 1])
            translate([x*board_hole_sq/2, y*board_hole_sq/2, board_z - 1])
                cylinder(d = post_hole_d, h = post_h + rear_t + 2);
        // vis M3 vers les bras, fraisure côté carte
        for (x = [-1, 1], y = [-1, 1])
            translate([x*arm_off, y*arm_off, 0]) {
                translate([0, 0, rear_back_z - 1]) cylinder(d = m3_d, h = rear_t + 2);
                translate([0, 0, rear_back_z + m3_csk_h]) mirror([0, 0, 1]) fraisure(m3_d, m3_head_d, m3_csk_h);
            }
    }
}

// cône de fraisure : diamètre d en bas, D en haut sur la hauteur h (+ 1 mm de dégagement)
module fraisure(d, D, h) {
    cylinder(d1 = d, d2 = D, h = h + 0.01);
    translate([0, 0, h]) cylinder(d = D, h = 1);
}

module porte_aimant() {
    // Disque vissé sur l'arrière de la cloche (4 vis M3), centré sur la
    // partie de 14 mm. Imprimer face "cloche" (lamage central) sur le plateau.
    difference() {
        cylinder(d = cup_od, h = cup_h);
        // logement de centrage sur la partie centrale (+ bout d'arbre)
        translate([0, 0, -0.01]) cylinder(d = boss_d + 0.3, h = recess_h);
        // logement de l'aimant, côté capteur (aimant COLLÉ : époxy ou cyano, ~8000 tr/min)
        translate([0, 0, cup_h - mag_h]) cylinder(d = mag_d + mag_clear, h = mag_h + 1);
        // 4 vis M3 tête fraisée : fraisure à clamp_t puis puits jusqu'en haut
        for (i = [0 : rotor_bolt_n - 1]) rotate([0, 0, rotor_bolt_ang + i * 360 / rotor_bolt_n])
            translate([rotor_bc_d / 2, 0, 0]) {
                translate([0, 0, -1]) cylinder(d = m3_d, h = cup_h + 2);
                translate([0, 0, clamp_t]) fraisure(m3_d, m3_head_d, m3_csk_h);
                translate([0, 0, clamp_t + m3_csk_h - 0.01]) cylinder(d = m3_head_d + 0.2, h = cup_h);
            }
    }
}

module cale(h = 0.5) {
    // rondelle à glisser sous la carte pour augmenter l'entrefer
    // (dans le chemin du courant si la cosse est côté capteur : la mettre côté opposé)
    difference() { cylinder(d = post_d, h = h); translate([0,0,-1]) cylinder(d = 3.4, h = h + 2); }
}

if (piece == "cadre") translate([0, 0, front_t]) rotate([180, 0, 0]) cadre();
else if (piece == "plaque_arriere") translate([0, 0, rear_front_z]) rotate([180, 0, 0]) plaque_arriere();
else if (piece == "porte_aimant") porte_aimant();
else if (piece == "cale") for (i = [0:3]) translate([i*10, 0, 0]) cale();
else {
    cadre();
    plaque_arriere();
    // aperçu moteur (transparent) et porte-aimant en place
    %translate([0, 0, -can_len]) cylinder(d = can_d, h = can_len);
    %translate([0, 0, -motor_len]) cylinder(d = boss_d, h = boss_h);
    translate([0, 0, -can_len]) mirror([0,0,1]) porte_aimant();
    // aperçu carte
    %translate([-25, -25, board_z - 1.6]) cube([50, 50, 1.6]);
}
