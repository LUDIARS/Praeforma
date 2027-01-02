-- Customer journey with an emotion curve, and the design principles that rule the specs (spec/schema/ux-principles.md).
-- PostgreSQL only: the C++ server reads and writes these through the screens under /ui.
CREATE TABLE IF NOT EXISTS ux_journey_stages (
  id          text PRIMARY KEY,
  project_id  text NOT NULL REFERENCES projects(id),
  ordinal     integer NOT NULL,
  name        text NOT NULL,
  phase       text NOT NULL DEFAULT '',
  action      text NOT NULL DEFAULT '',
  scene_ref   text NOT NULL DEFAULT '',
  emotion     text NOT NULL DEFAULT '',
  valence     integer NOT NULL CHECK (valence BETWEEN -5 AND 5),
  cause       text NOT NULL DEFAULT '',
  observed    integer CHECK (observed BETWEEN -5 AND 5),
  revision    integer NOT NULL DEFAULT 1,
  created_by  text NOT NULL,
  created_at  timestamptz NOT NULL DEFAULT now(),
  updated_at  timestamptz NOT NULL DEFAULT now(),
  UNIQUE (project_id, ordinal) DEFERRABLE INITIALLY DEFERRED
);

-- draft: being written. adopted: rules the specs. retired: no longer rules, kept so that the specs that followed it can be found.
CREATE TABLE IF NOT EXISTS spec_principles (
  id          text PRIMARY KEY,
  project_id  text NOT NULL REFERENCES projects(id),
  code        text NOT NULL,
  title       text NOT NULL,
  statement   text NOT NULL,
  reason      text NOT NULL DEFAULT '',
  state       text NOT NULL DEFAULT 'draft' CHECK (state IN ('draft', 'adopted', 'retired')),
  revision    integer NOT NULL DEFAULT 1,
  created_by  text NOT NULL,
  adopted_by  text,
  adopted_at  timestamptz,
  created_at  timestamptz NOT NULL DEFAULT now(),
  updated_at  timestamptz NOT NULL DEFAULT now(),
  UNIQUE (project_id, code)
);

-- Which stages of the journey a principle is drawn from.
CREATE TABLE IF NOT EXISTS spec_principle_grounds (
  principle_id  text NOT NULL REFERENCES spec_principles(id) ON DELETE CASCADE,
  stage_id      text NOT NULL REFERENCES ux_journey_stages(id) ON DELETE CASCADE,
  PRIMARY KEY (principle_id, stage_id)
);

-- What was decided between a spec and a principle. spec_version and principle_revision are the ones that were looked at:
-- when either moves on, the decision has to be looked at again.
CREATE TABLE IF NOT EXISTS spec_principle_follows (
  spec_id             text NOT NULL REFERENCES specs(id),
  principle_id        text NOT NULL REFERENCES spec_principles(id) ON DELETE CASCADE,
  stance              text NOT NULL CHECK (stance IN ('follows', 'conflicts')),
  note                text NOT NULL DEFAULT '',
  spec_version        integer NOT NULL,
  principle_revision  integer NOT NULL,
  decided_by          text NOT NULL,
  decided_at          timestamptz NOT NULL DEFAULT now(),
  PRIMARY KEY (spec_id, principle_id)
);
CREATE INDEX IF NOT EXISTS idx_spec_principle_follows_principle ON spec_principle_follows(principle_id);
