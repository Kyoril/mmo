-- Accounts and characters for tools/realm_load/run.ps1. @clients, @template and the database names come from there.
--
-- Account n is LOAD0000n with a fixed session key, so its client connects to the realm without a login at the login server.
-- Character n is a copy of the template character that realm_load --prepare created for account 1. The names have to match
-- src/realm_load/load_identity.cpp.

SET SESSION cte_max_recursion_depth = 1000000;

INSERT INTO `{login}`.`account` (`username`, `k`)
WITH RECURSIVE numbers AS (SELECT 1 AS n UNION ALL SELECT n + 1 FROM numbers WHERE n < {clients})
SELECT CONCAT('LOAD', LPAD(n, GREATEST(5, LENGTH(n)), '0')), '{sessionKey}' FROM numbers;
