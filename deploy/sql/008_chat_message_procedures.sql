DROP PROCEDURE IF EXISTS save_chat_message_begin;
DROP PROCEDURE IF EXISTS save_chat_message_finish;

DELIMITER $$
CREATE PROCEDURE save_chat_message_begin(
  IN p_from_uid INT,
  IN p_to_uid INT,
  IN p_payload MEDIUMTEXT,
  IN p_client_msg_id VARCHAR(64),
  IN p_conversation_id VARCHAR(64)
)
BEGIN
  INSERT INTO messages
    (from_uid, to_uid, payload, client_msg_id, conversation_id, status, create_time)
  VALUES
    (p_from_uid, p_to_uid, p_payload, p_client_msg_id, p_conversation_id, 0, NOW())
  ON DUPLICATE KEY UPDATE id=LAST_INSERT_ID(id);

  SELECT LAST_INSERT_ID() AS id;
END$$

CREATE PROCEDURE save_chat_message_finish(
  IN p_server_msg_id BIGINT,
  IN p_payload MEDIUMTEXT,
  IN p_write_outbox BOOLEAN,
  IN p_traceparent VARCHAR(55)
)
BEGIN
  UPDATE messages SET payload=p_payload WHERE id=p_server_msg_id;

  IF p_write_outbox THEN
    INSERT INTO outbox
      (event_id, aggregate_type, aggregate_id, event_type, payload, traceparent,
       status, available_at, created_at)
    VALUES
      (CONCAT('message:', p_server_msg_id, ':created'), 'message',
       CAST(p_server_msg_id AS CHAR), 'MessageCreated', p_payload, p_traceparent,
       0, NOW(), NOW())
    ON DUPLICATE KEY UPDATE payload=VALUES(payload), available_at=NOW();
  END IF;
END$$
DELIMITER ;
