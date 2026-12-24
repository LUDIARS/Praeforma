// Domain: native-server
#pragma once
//一回限りのコマンドの、OS ごとに違う所。実体は platform_win.cpp と platform_posix.cpp (native/CMakeLists.txt が選ぶ)。
//引数の読み取り (utf8_args) も同じファイルに置く

namespace pf::cli {

//メッセージは UTF-8。Windows のコンソールの文字コードを、生きている間だけ合わせる。ほかの OS は端末が UTF-8 なので何も変えない
class ConsoleUtf8 {
public:
	ConsoleUtf8();
	~ConsoleUtf8();
	ConsoleUtf8(const ConsoleUtf8&) = delete;
	ConsoleUtf8& operator=(const ConsoleUtf8&) = delete;

private:
	unsigned previous_ = 0;	//元の文字コード。0 なら戻さない
};

}
