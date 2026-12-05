# Proving-gobang

Description:
* This is a project in order find the game theoretic value of the MxNxK problem with M=N=infty, K=7.
With other words: - we want to prove (Does exists win-strategy for player one?) in the 7-in-a-row game on infinite board. 

# Install:
```
git clone https://github.com/dczifra/proving_gobang_public.git
cd proving_gobang_public
docker pull doma945/amoba:latest
```

# RUN the proof
```
docker run --mount type=bind,source="$(pwd)",target=/amoba -it doma945/amoba:latest bash
cd amoba
./docker/install.sh
cd /amoba/build
./AMOBA
```

# Test the proof

```
// from the above container
./AMOBA --test
```
# Solutions for 4 x 15 and 4 x 16

Run alone, the solver proved the 4 x n boards up to n = 13 for us (24 M nodes and 10 GB for
4 x 13) and did not finish 4 x 14 in 30 GB. `proofs/` holds attacker strategies for four larger boards.
The solver cannot find them alone, but it can check them and play them:

| file | COL | DIFFERENT_CORNER | records | of them leaves | size |
|---|---|---|---|---|---|
| `proofs/4x15_same_side.sol` | 15 | false | 14,766 | 13,223 | 709 KB |
| `proofs/4x15_opposite_sides.sol` | 15 | true | 14,342 | 12,694 | 688 KB |
| `proofs/4x16_same_side.sol` | 16 | false | 9,992 | 8,503 | 480 KB |
| `proofs/4x16_opposite_sides.sol` | 16 | true | 8,415 | 7,164 | 404 KB |

`DIFFERENT_CORNER` (in `classic_2corners`, `src/heuristic.cpp`) puts the second 2-line in the
top right corner (false, as shipped: both 2-lines on the same side) or in the bottom right
corner (true: opposite sides).

A file has the format of `data/proof/old/<ROW>x<COL>.csv`: 48-byte records, the `Board`
followed by pn and dn, all with pn = 0. It starts at the empty board and holds the positions
the solver cannot close by itself: wherever its PN search proves a position within 200,000
states, alone and with an empty table, the file stops with a record marked as a leaf (byte 25
set to 1, which is padding of `Board`). In the other positions the attacker's move was found
by another solver (a df-pn search with endgame tables) and the file goes on below it, for
every reply of the defender.

## Verify

`VERIFY` (`test/verify.cpp`) checks a file with the solver's own board, simplification, move
generator and search: from the empty board every position reached must be an attacker win on
the board, a record with one accepted child (attacker to move) or with all children accepted
(defender to move), or a leaf record that the PN search proves within 400,000 states. Nothing
in a file is trusted. The board size and the 2-lines are compile-time settings, so each file
needs its own build:

```
for cfg in "15 false same_side" "15 true opposite_sides" "16 false same_side" "16 true opposite_sides"; do
    set -- $cfg
    sed -i "s/^const unsigned int COL=.*/const unsigned int COL=$1;/" include/common.h
    sed -i "s/bool DIFFERENT_CORNER = .*/bool DIFFERENT_CORNER = $2;/" src/heuristic.cpp
    mkdir -p build_4x$1_$3
    (cd build_4x$1_$3 && cmake .. -DCMAKE_BUILD_TYPE=Release && make -j8 AMOBA VERIFY \
        && ./VERIFY ../proofs/4x$1_$3.sol)
done
```

(With cmake 4 and gcc 15 add `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` and
`-DCMAKE_CXX_FLAGS_RELEASE="-include cstdint -include limits -include cstring -include climits"`
to the cmake command.) A check takes three to five minutes on one core, nearly all of it in
the searches of the leaf records, and ends with

```
RESULT: ACCEPTED (complete attacker strategy from the empty board)
```

The exit code is 0 only for an accepted file. The files are made for the solver with the
`one_way` fix (`Board::one_way`, the first commit after 830df79).

## Play

In one of the build directories above:

```
./AMOBA --test ../proofs/4x16_same_side.sol
```

The solver plays the attacker (`o`), you play the defender (`x`) and enter your moves as
`row col`. The board shown is the solver's simplified board: forced replies are played at
once, so you are asked only where the defender has a choice, and cells that can no longer be
part of a line are shown as `x`. Where the file stops, the solver searches (at most a second
or two) and plays on until a line is complete.
