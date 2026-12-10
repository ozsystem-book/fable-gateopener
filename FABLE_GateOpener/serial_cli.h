// =============================================================================
// serial_cli.h
//   CLI 명령 시스템 - {cmd, func, help} 구조체 배열 패턴
//   - 시리얼(USB-CDC)과 Web Console에서 동일 명령셋 사용
//   - 출력은 Print& 인자로 추상화 → Serial / WebResponseStream 등 어디든 가능
//
//   [실행 흐름]
//     1) Cli::handleSerial() 가 매 loop() 마다 시리얼 입력 누적
//     2) 개행 감지 시 parseAndDispatch() 호출
//     3) 명령 토큰화 → CLI_TABLE 검색 → 매칭 함수 호출
//
//   [확장]
//     Web Console에서 POST /api/cli body를 그대로 parseAndDispatch() 에 전달
//
//   책 매핑:
//     - Ch 13: CLI Commands (시리얼 + 웹 공유)
// =============================================================================
#pragma once

#include <Arduino.h>

// 전방 선언
class DevDoorLock;

// CLI 명령 함수 시그니처
//   argc: 인자 개수 (argv[0]은 명령 자체)
//   argv: 인자 배열 (NULL terminated 아님, argc로 판단)
//   out:  출력 스트림 (Serial 또는 Web 응답)
//   반환값: 0=성공, 음수=오류 (호출자에게 의미 있는 코드)
typedef int (*CliFunc)(int argc, const char** argv, Print& out);

struct CliCommand {
  const char* cmd;
  CliFunc     func;
  const char* help;
};

class Cli {
public:
  // 의존성 주입 - DevDoorLock 인스턴스 연결
  static void begin(DevDoorLock* lock);

  // 시리얼 입력 폴링 - main loop()에서 매번 호출
  static void handleSerial();

  // 명령 라인 파싱 후 실행 (Web Console에서도 호출)
  // line: 개행 없는 명령 문자열
  static int parseAndDispatch(const char* line, Print& out);

  // 직접 명령 실행 (테스트/내부용)
  static int dispatch(int argc, const char** argv, Print& out);

  // 외부 공개 - help 명령에서 테이블 순회 시 사용
  static const CliCommand* table();
  static size_t tableSize();
};
