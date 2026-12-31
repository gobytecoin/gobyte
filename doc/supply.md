# Supply of GBX

GoByte has **no hard cap** on the total number of coins. The supply follows from the block reward, which gets smaller
over time. The often mentioned 31.8 million GBX is not a maximum supply, see [below](#the-318-million-in-the-code).

## Block reward on mainnet

- Block 1 created 850,000 GBX.
- The full reward started at 15 GBX per block. It falls by 1/12 (about 8.33%) every 210,240 blocks. This is one year at
  the target of one block every 2.5 minutes.
- Since block 158,562, 10% of the full reward is not paid out with the block. It is the budget of the treasury. Miners and
  masternodes share the other 90%.
- Every 17,280 blocks, a superblock can pay out the treasury budget of that cycle to approved proposals. Budget that isn't
  used is never created.

Transaction fees move existing coins and don't change the supply.

## Expected supply

The real supply is between the two columns. It depends on how much of the treasury budget the superblocks pay out.

| Block | Full reward afterwards | Supply without treasury | Supply with the whole treasury budget |
|---:|---:|---:|---:|
| 210,240 | 13.75 GBX | 3.93 million | 4.00 million |
| 840,960 | 10.59 GBX | 11.10 million | 11.96 million |
| 1,681,920 | 7.48 GBX | 18.17 million | 19.82 million |
| 2,522,880 | 5.28 GBX | 23.16 million | 25.37 million |
| 4,204,800 | 2.63 GBX | 29.17 million | 32.05 million |
| 6,307,200 | 1.10 GBX | 32.64 million | 35.91 million |
| 8,409,600 | 0.46 GBX | 34.10 million | 37.52 million |
| 21,024,000 | 0.0025 GBX | 35.14 million | 38.68 million |
| Later | towards 0 | about 35.15 million | about 38.69 million |

The numbers follow from the rules in the code and assume that every miner claims the whole reward. The supply passes
31.8 million at block 5,607,972 without the treasury, and at block 4,118,866 at the earliest with it.

Because amounts are rounded to whole duffs (0.00000001 GBX), the reward never reaches zero. It stays at 11 duffs per block
in the end. That is about 0.02 GBX in 210,240 blocks.

## The 31.8 million in the code

`MAX_MONEY` in `src/amount.h` is 31,800,000 GBX. It is a check against invalid amounts: no single output, and no sum of the
inputs, outputs or fees that are checked together, may be larger. Nodes don't compare it with the total supply, and
block rewards don't stop when the supply reaches it.

The block reward is calculated in `GetBlockSubsidy()` in `src/validation.cpp`, and the budget of a superblock in
`CSuperblock::GetPaymentsLimit()` in `src/governance/governance-classes.cpp`.
