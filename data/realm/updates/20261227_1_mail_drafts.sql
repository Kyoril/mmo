-- The mails world nodes have sent, by the random number of the draft, so that a draft that arrives a second time writes nothing. Not part
-- of `mail`, because the recipient may have deleted the mail by then. The hub removes old entries when it starts.
CREATE TABLE IF NOT EXISTS `mail_drafts` (
  `sender` bigint unsigned NOT NULL,
  `draft` bigint unsigned NOT NULL,
  `created_at` bigint unsigned NOT NULL,
  PRIMARY KEY (`sender`, `draft`),
  KEY `idx_mail_drafts_created_at` (`created_at`)
) ENGINE=InnoDB DEFAULT CHARSET=utf8mb4;
