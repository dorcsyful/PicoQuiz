import socket
import csv
import json
import random
import time
import signal
import sys
import pandas as pd
 
# -------------------------------------------------------
# CONFIGURATION
CSV_FILE = "data.parquet"   # path to questions file
HOST = ""                        # empty string = listen on all interfaces
PORT = 5000
MAX_QUESTION_LEN = 150           # skip questions longer than this
NUMBER_OF_QUESTIONS = 10
# -------------------------------------------------------
 
def handle_exit(sig, frame):
    print("\nShutting down...")
    sys.exit(0)
 
signal.signal(signal.SIGINT, handle_exit)
 
def load_questions(filepath):
    df = pd.read_parquet(filepath)
    questions = []
    skipped_malformed = 0
    skipped_long = 0
 
    for _, row in df.iterrows():
        try:
            category = str(row['category']).strip()
            question = str(row['question']).strip()
            options  = list(row['choices'])
            correct  = str(row['answer']).strip()
 
            if len(options) != 4:
                skipped_malformed += 1
                continue
            if correct not in options:
                skipped_malformed += 1
                continue
            if len(question) > MAX_QUESTION_LEN:
                skipped_long += 1
                continue
 
            questions.append((category, question, options, correct))
 
        except (KeyError, TypeError):
            skipped_malformed += 1
 
    print(f"Loaded {len(questions)} questions.")
    print(f"  Skipped {skipped_long} questions over {MAX_QUESTION_LEN} characters.")
    print(f"  Skipped {skipped_malformed} malformed rows.")
    return questions
 
def format_question(category, question, options, correct, number):
    """
    Shuffles answers and returns a pipe-separated string.
    Format: question|A|B|C|D|correct_index|question_number
    Options are truncated to 28 chars for display but question is sent in full.
    """
    options = options[:]
    random.shuffle(options)
    correct_index = options.index(correct)
 
    parts = [question]                   # full question, no truncation
    parts += [o for o in options] # options truncated for LCD width
    parts.append(str(correct_index))
    parts.append(str(number))
    return "|".join(parts)
 
def run_quiz_round(conn, questions, number_of_questions):
    random.shuffle(questions)
    q_index = 0
    score   = 0
    total   = 0
    try:
        while q_index < NUMBER_OF_QUESTIONS:
            category, question, options, correct = questions[q_index]
            message = format_question(category, question, options, correct, q_index + 1)

            conn.sendall((message + "\n").encode('utf-8'))
            print(f"\nQ{q_index + 1} [{category}]: {question}")
            print(f"Waiting for answer...")

            try:
                data = b""
                while b"\n" not in data:
                    chunk = conn.recv(16)
                    if not chunk:
                        raise ConnectionResetError("Pico disconnected")
                    data += chunk

                answer = data.decode('utf-8').strip()
                correct_index = int(message.split("|")[5])

                if answer.isdigit() and int(answer) == correct_index:
                    score += 1
                    total += 1
                    print(f"CORRECT! Score: {score}/{total}")
                    conn.sendall(f"CORRECT|{score}|{total}\n".encode('utf-8'))
                
                else:
                    total += 1
                    correct_text = message.split("|")[correct_index + 1]
                    print(f"WRONG. Correct: {correct_text}. Score: {score}/{total}")
                    conn.sendall(f"WRONG|{correct_text}|{score}|{total}\n".encode('utf-8'))

                q_index += 1
                time.sleep(0.1)

            except socket.timeout:
                print("Timed out waiting for answer.")
                conn.sendall("TIMEOUT\n".encode('utf-8'))
                q_index += 1

        # All questions done
        restart_game = 0
        conn.sendall(f"GAMEOVER|{score}|{total}\n".encode('utf-8'))
        print(f"\nGame over! Final score: {score}/{total}")
        print("Waiting for player response")
        
        data = b""
        while b"\n" not in data:
            chunk = conn.recv(16)
            if not chunk:
                raise ConnectionResetError("Pico disconnected")
            data += chunk

        replay_decoded = data.decode('utf-8').strip()
        if replay_decoded == "0":
            print("Player restarted the game")
            conn.sendall("RESTART\n".encode('utf-8'))
            return 'replay'
        else:
            print("The game has finished.")
            return 'exit'
            
    except (ConnectionResetError, BrokenPipeError, OSError) as e:
        print(f"Connection lost: {e}")
        return 'disconnected'

    
def run_server():
    questions = load_questions(CSV_FILE)
    if not questions:
        print("No questions loaded — check your file path and format.")
        return
 
 
    server_sock = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    server_sock.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    server_sock.bind((HOST, PORT))
    server_sock.listen(1)
    server_sock.settimeout(1.0)  # allows Ctrl+C to work
 
    while True:
        print(f"\nWaiting for Pico to connect on port {PORT}... (Ctrl+C to stop)")
        conn = None
        while conn is None:
            try:
                conn, addr = server_sock.accept()
            except socket.timeout:
                continue
 
        print(f"Pico connected from {addr}")
        conn.settimeout(120)
 
        while True:
            result = run_quiz_round(conn, questions,NUMBER_OF_QUESTIONS)
            
            if result == 'replay':
                print("Starting new round")
                time.sleep(0.5)
                continue
            elif result == 'exit':
                print("Game finished.")
                break
            else:
                print("Waiting for Pico to reconnect")
            
        try:
            conn.close()
        except:
            pass
            
        if result == 'exit':
            break
 
    server_sock.close()
 
if __name__ == "__main__":
    run_server()
