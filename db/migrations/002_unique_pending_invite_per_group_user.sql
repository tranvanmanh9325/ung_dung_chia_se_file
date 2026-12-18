BEGIN;

CREATE TABLE IF NOT EXISTS invites (
    id BIGINT GENERATED ALWAYS AS IDENTITY PRIMARY KEY,

    group_id BIGINT NOT NULL,
    owner_id BIGINT NOT NULL,
    invitee_id BIGINT NOT NULL,

    status VARCHAR(16) NOT NULL DEFAULT 'PENDING'
        CHECK (status IN ('PENDING', 'ACCEPTED', 'REJECTED')),

    created_at TIMESTAMPTZ NOT NULL DEFAULT CURRENT_TIMESTAMP,

    FOREIGN KEY (group_id)
        REFERENCES groups(id)
        ON DELETE CASCADE,

    FOREIGN KEY (owner_id)
        REFERENCES users(id)
        ON DELETE CASCADE,

    FOREIGN KEY (invitee_id)
        REFERENCES users(id)
        ON DELETE CASCADE,

    CHECK (owner_id <> invitee_id)
);

CREATE UNIQUE INDEX IF NOT EXISTS idx_invites_unique_pending_per_group_invitee
    ON invites (group_id, invitee_id)
    WHERE status = 'PENDING';

COMMIT;
