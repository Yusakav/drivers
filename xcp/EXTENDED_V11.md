# XCP Extended V1.1

Extended data is sent sequentially: each chunk is followed by its matching GoodCRC before the next chunk is queued. Request Chunk is incompatible with this mode and causes link recovery. `XCP_EXTENDED_MODE` is a compile-time setting and must be 11 on both endpoints. Header Revision is unchanged; the wire protocol has no capability negotiation, so deployment must ensure both devices use V1.1. Mixed V1.0/V1.1 peers cannot be reliably detected at connection time.

The seven existing host regression executables pass after migrating the Extended tests to sequential push. A 131308-byte V1.1 simulation, CH582M target build, and hardware validation have not been performed. Never interpret the host tests as hardware acceptance.
