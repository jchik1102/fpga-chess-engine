"""Injects one bug at a time into the chess hardware and checks that the tests catch it."""
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
U, P, N, L = "chess_unit.sv", "attack_probe.sv", "nnue.sv", "move_list.sv"
BUGS = [
    ("rays wrap round the board edge", P, "e = e | (((e & empty) << 1) & NOT_A);", "e = e | ((e & empty) << 1);"),
    ("one knight jump missing", P, "((at << 17) & NOT_A) | ", ""),
    ("double push from any rank", P, "if (target[5:3] == (by ? 3'd6 : 3'd1)) push = push", "push = push"),
    ("double push over a piece", P, "(one_s & empty) >> 8", "one_s >> 8"),
    ("accumulator update never subtracts", N, "acc[1][i] <= r2 ? acc[1][i] - ACC'(q[1][i]) :", "acc[1][i] <= r2 ? acc[1][i] :"),
    ("activation not limited at 127", N, "value_now > 127 ? 7'd127", "value_now > 126 ? 7'd126"),
    ("wrong output row", U, "3'((pieces - 6'd1) >> 2)", "3'(pieces >> 2)"),
    ("captured en passant pawn not restored", U, "wr_a = is_ep; sq_a = ep_victim; pc_a = taken;", "wr_a = 0; sq_a = ep_victim; pc_a = taken;"),
    ("illegal moves accepted", U, "wire illegal_now = |attackers;", "wire illegal_now = 0;"),
    ("king square not updated", U, "if (wr_b && pc_b[2:0] == KING) king_at", "if (wr_b && pc_b[2:0] == KING && ply != 2) king_at"),
    ("promotion only straight ahead", U, "promo_moves[3*f+2] = seventh[f] && f < 7 && eighth_theirs[(f + 1) % 8];", "promo_moves[3*f+2] = 0;"),
    ("depth limit off by one", U, "nn_score >= beta || left == 0", "nn_score >= beta || left == 1"),
    ("beta cut only when above", U, "            if (-value >= beta) begin value <= -value;", "            if (-value > beta) begin value <= -value;"),
    ("delta rule compares wrongly", U, "18'sd200 <= 18'(alpha)", "18'sd200 < 18'(alpha)"),
    ("bad captures also skipped in check", U, "guard && low && !check", "guard && low"),
    ("no extra ply for checks", U, "|attackers && ply != 0 && ply < 6", "1'b0"),
    ("extra ply at any depth", U, "ply != 0 && ply < 6", "ply != 0 && ply < 7"),
    ("mate distance wrong", U, "-18'sd32000 + $signed(18'(ply))", "-18'sd32000"),
    ("stalemate scored as mate", U, "check ? 16'(-18'sd32000", "1'b1 ? 16'(-18'sd32000"),
    ("futile quiet moves searched", U, "else if (low && !futile)", "else if (low)"),
    ("king never moves quietly", U, "PAWN: kind <= KING;\n", "PAWN: state <= S_FINISH;\n"),
    ("null move in check", U, "wire null_now = !check && ", "wire null_now = "),
    ("null moves only from 3 plies", U, "deep >= 4'd2 && ply != 0 && !after_null", "deep >= 4'd3 && ply != 0 && !after_null"),
    ("two null moves in a row", U, "ply != 0 && !after_null && winning", "ply != 0 && winning"),
    ("null move with only pawns", U, " && (ours & (is_knight | is_bishop | is_rook | is_queen)) != 0;", ";"),
    ("null move's mate score kept", U, "value < -16'sd31744 ? beta : -value", "-value"),
    ("reductions start one move early", U, "tried == 3'd4;", "tried >= 3'd3;"),
    ("illegal moves counted", U, "if (illegal_now) begin illegal <= 1;", "if (illegal_now) begin tried <= tried_now; illegal <= 1;"),
    ("reduced search trusted at exactly beta", U, "if (late) begin if (-value >= beta)", "if (late) begin if (-value > beta)"),
    ("hash table ignores the depth", U, "4'(found.deep) >= deep_now", "1'b1"),
    ("hash table bounds swapped", U, "found.lower ? found.score >= beta", "!found.lower ? found.score >= beta"),
    ("key without the side to move", U, "key_now = pieces_key ^ (side ? SIDE_KEY : 27'd0)", "key_now = pieces_key"),
    ("one bit of the keys missing", N, "assign key[i] = qa[8];", "assign key[i] = i != 3 && qa[8];"),
    ("far ahead: good enough all the same", U, " && beta < 16'sd1000 && beta > -16'sd1000", ""),
    ("far behind: good enough all the same", U, " && beta > -16'sd1000", ""),
    ("mate scores stored", U, "ply != 0 && storable", "ply != 0"),
    ("key not restored after an illegal move", U, "else if (state == S_UNMAKE3) pieces_key", "else if (state == S_UNMAKE3 && !illegal) pieces_key"),
    ("killer tried twice", U, "{to, from} == killer || in_tops", "in_tops"),
    ("captures become killers", U, "cut_now && low && taken == 0 &&", "cut_now && low &&"),
    ("table's capture not checked with the probe", U, "attackers[from] && stage == FIRST", "stage == FIRST", "collide"),
    ("table's quiet move jumps over pieces", U, ": reach[to] && !futile);", ": !futile);"),
    ("history of the wrong side", U, "history_at <= {us, mover[2:0], to};", "history_at <= {!us, mover[2:0], to};"),
    ("history ignores the depth", U, "deep > 4'd3 ? 2'd3 : deep[1:0]; history_at", "2'd1; history_at"),
    ("history of captures too", U, "!illegal && taken == 0 && !is_promo && !(single", "!illegal && !is_promo && !(single"),
    ("history counts a reduced search that is repeated", U, "&& !(late && -value >= beta);", ";"),
    ("of equal histories the last goes first", U, "history_q > top_history[k];", "history_q >= top_history[k];"),
    ("fourth best move forgotten", U, "if (top_at == 3'd4 ||", "if (top_at == 3'd3 ||"),
    ("best moves tried again in the scan", U, "{to, from} == killer || in_tops", "{to, from} == killer"),
    ("best moves not restored after a search", U, "tops <= saved.tops; top_at <= saved.top_at;", "top_at <= saved.top_at;"),
    ("killer taken into the best moves", U, "{to, from} != first && {to, from} != killer && !rst", "{to, from} != first && !rst"),
    ("table's move not checked for the right side", U, "mover[3] == us && !(mover", "!(mover", "collide"),
    ("table's bad capture not left out", U, "stage == FIRST && !(guard && !check && worth(mover[2:0]) > worth(taken[2:0]))", "stage == FIRST", "collide"),
    ("exchange: pieces that captured stay in the way", U, "gone[scan_at] <= 1; by <= !by;", "by <= !by;"),
    ("exchange: the first piece stays in the way", U, "gone <= 64'd1 << scan_at;", "gone <= 0;"),
    ("exchange: always the same side captures", U, "gone[scan_at] <= 1; by <= !by;", "gone[scan_at] <= 1;"),
    ("exchange: a king may capture a guarded piece", U, "(attackers != 0) == (by != us)", "by == us"),
    ("exchange: stops when even counts as a loss", U, "by == us ? balance_next >= 0", "by == us ? balance_next > 0"),
    ("exchange: the other side stops one step late", U, ": balance_next < 0);", ": balance_next < -15'sd100);"),
    ("exchange: knight dearer than bishop", U, "KNIGHT, BISHOP: return 15'sd300;", "KNIGHT: return 15'sd320; BISHOP: return 15'sd300;"),
    ("exchange: dearest piece first", U, "swap_least = |(attackers & is_pawn) ? PAWN :", "swap_least = |(attackers & is_queen) ? QUEEN : |(attackers & is_pawn) ? PAWN :"),
    ("exchange: no more captures counts for the wrong side", U, "attackers == 0 ? by == us", "attackers == 0 ? by != us"),
    ("exchange: scan goes on with the wrong attackers", U, "state <= swap_loses ? S_SWAPPED : S_MAKE1;", "state <= swap_loses ? S_ATTACKER : S_MAKE1;"),
    ("child: en passant captures a pawn of the own side", U, "child_ep ? {!start_side, PAWN}", "child_ep ? {start_side, PAWN}"),
    ("child: en passant captures nothing", U, "child_ep ? {!start_side, PAWN} : board[child_to]", "board[child_to]"),
    ("list: a pawn captures its own side", P, "one_ne | one_nw) & (enemy | passant)", "one_ne | one_nw) & (~empty | passant)"),
    ("list: capture that promotes listed twice", P, " & 64'h00ffffffffffff00", ""),
    ("list: no en passant", U, "listing && ep_valid ? 64'd1 << ep", "listing && ep_valid ? 64'd0"),
    ("list: rook does not capture", P, "chess_pkg::ROOK: strike = (n | s | e | w) & enemy", "chess_pkg::ROOK: strike = (n | s | e) & enemy"),
    ("list: only three kinds of promotion", U, "if (promo_kind == 0) promo", "if (promo_kind == 1) promo"),
    ("list: castling only to one side", U, "castles <= castles[0] ? castles & 2'b10 : 2'b00", "castles <= 2'b00"),
    ("list: castling to the queen's side goes to b1", U, "castles[0] ? 3'd6 : 3'd2", "castles[0] ? 3'd6 : 3'd1"),
    ("list: guarding pawns look the wrong way", U, "pawn_attacks = us ?", "pawn_attacks = !us ?"),
    ("list: guarding pawns reach round the edge", U, "((their_pawns << 9) & 64'hfefefefefefefefe)", "(their_pawns << 9)"),
    ("list: equal trades count as losing", L, "mover[2:0] > taken[2:0]", "mover[2:0] >= taken[2:0]"),
    ("list: table's move not left out", L, "move_2 && word != hash", "move_2"),
    ("list: table's move of the list before", L, "if (start) begin hash <= start_hash;", "if (start) begin hash <= hash;"),
    ("list: killers swapped", L, "word == killer_a) item[31:16] = 16'd51769", "word == killer_a) item[31:16] = 16'd51767"),
    ("list: history of the wrong side", L, "history[{mover[3], mover[2:0], to}]", "history[{!mover[3], mover[2:0], to}]"),
    ("list: negative history first", L, "{!history_q[15], history_q[14:0]}", "history_q"),
    ("list: double step is an ordinary one", L, "leap ? 4'd1", "leap ? 4'd0"),
    ("list: second best forgotten when beaten twice", L, "begin best <= now; second <= best; end", "best <= now;"),
    ("list: last move of a pass lost", L, "read_last <= reading && at + 8'd1 == count", "read_last <= reading && at + 8'd2 == count"),
    ("list: moves of the pass before come back", L, "count <= stored; stored <= 0;", "count <= stored;"),
    ("list: old moves in a new list", L, "if (start || rst) begin best <= 0; second <= 0;", "if (start || rst) begin second <= 0;"),
]


def run(job):
    n, (name, file, old, new, *collide) = job
    copy = ROOT / f"build/mutant{n}/rtl"
    shutil.rmtree(copy, ignore_errors=True)
    shutil.copytree(ROOT / "rtl", copy)
    text = (copy / file).read_text()
    assert text.count(old) >= 1, name
    (copy / file).write_text(text.replace(old, new, 1))
    subprocess.run(["bash", "scripts/build_unit.sh", f"mutant{n}/sim", str(copy)], cwd=ROOT, check=True, env={**__import__("os").environ, "UNIT_ONLY": "1", **({"COLLIDE": "1"} if collide else {})})
    for seed in (2, 1, 4, 3, 6, 5, 8, 7):
        p = subprocess.run([str(ROOT / f"build/mutant{n}/sim/unit_sim"), str(seed)] + (["3000", "endgames"] if seed % 2 == 0 else ["3000"]), capture_output=True, text=True, timeout=900)
        if "UNIT_PASS" not in p.stdout:
            why = [x for x in p.stdout.splitlines() if "UNIT_FAIL" in x]
            return f"caught, seed {seed}: {name} ({why[0][10:] if why else 'stopped'})"
    return f"MISSED: {name}"


chosen = [x for x in enumerate(BUGS) if len(sys.argv) < 2 or any(a in x[1][0] for a in sys.argv[1:])]
for _, (name, file, old, *_) in chosen:
    assert (ROOT / "rtl" / file).read_text().count(old) >= 1, f"no longer in {file}: {name}"
with ThreadPoolExecutor(6) as pool:
    lines = list(pool.map(run, chosen))
caught = sum(x.startswith("caught") for x in lines)
lines.append(f"MUTANTS {'PASS' if caught == len(chosen) else 'FAIL'}: {caught} of {len(chosen)} injected bugs caught")
(ROOT / "results/unit").mkdir(parents=True, exist_ok=True)
if len(chosen) == len(BUGS):
    (ROOT / "results/unit/mutants.log").write_text("\n".join(lines) + "\n")
print("\n".join(lines))
