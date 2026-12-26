-- Delegation requests that Concordia has not acknowledged yet (spec/schema/cc-submissions.md).
-- Written together with the cc_links row before the request is sent, and deleted once the delegation's number is known.
-- projects is a JSON array of names, tried in order. The same request is sent again until it is acknowledged or given up.
CREATE TABLE IF NOT EXISTS cc_submissions (
  link_id       text PRIMARY KEY REFERENCES cc_links(id) ON DELETE CASCADE,
  requested_by  text NOT NULL,
  projects      text NOT NULL,
  title         text NOT NULL,
  body          text NOT NULL,
  reference     text NOT NULL,
  created_at    timestamptz NOT NULL DEFAULT now()
);
