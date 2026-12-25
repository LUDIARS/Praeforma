-- Ledger of accepted chain requests, kept across restarts (spec/schema/service-chains.md, AIFormat protocol/stateful-process-chain.md).
-- One row per accepted request: the caller, the chain and the call unit identify it.
-- record is the JSON text of the last envelope whose changes may be sent. keep_until_ms is UNIX epoch milliseconds.
CREATE TABLE IF NOT EXISTS service_chains (
  caller         text NOT NULL,
  chain          text NOT NULL,
  call           text NOT NULL,
  operation      integer NOT NULL,
  seq            bigint NOT NULL CHECK (seq > 0),
  record         text NOT NULL,
  keep_until_ms  bigint NOT NULL,
  updated_at     timestamptz NOT NULL DEFAULT now(),
  PRIMARY KEY (caller, chain, call)
);
CREATE INDEX IF NOT EXISTS idx_service_chains_keep_until ON service_chains(keep_until_ms);
