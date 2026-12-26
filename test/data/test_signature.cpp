// SPDX-License-Identifier: MIT
//
// SPDX-FileCopyrightText: Copyright (c) 2026 Otonashi Horobu

#include <refrain/data/signature.hpp>

#include <boost/ut.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <new>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace boost::ut;
using refrain::data::initialize;
using refrain::data::keypair_from_seed;
using refrain::data::ml_dsa_65_keypair;
using refrain::data::ml_dsa_65_public_key;
using refrain::data::ml_dsa_65_secret_key;
using refrain::data::ml_dsa_65_seed;
using refrain::data::parse_public_key_hex;
using refrain::data::parse_secret_key_hex;
using refrain::data::parse_seed_hex;
using refrain::data::parse_signature_hex;
using refrain::data::sign;
using refrain::data::signature;
using refrain::data::to_hex;
using refrain::data::verify;

// Pure ML-DSA-65 (FIPS 204, empty context) known-answer vector: seed
// 000102..1f is expanded by keypair_from_seed, and the fixed message is
// signed with OpenSSL's deterministic parameter. The public key matches the
// OpenSSL 3.6.5 raw ML-DSA-65 key expansion for the same seed; the signature
// is reproduced by `openssl pkeyutl -sign -rawin -pkeyopt deterministic:1`
// under OpenSSL 3.6.5 and verifies with the pinned public key.
constexpr std::string_view known_answer_seed_hex{
    "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"};
constexpr std::string_view known_answer_message{"refrain rfmod manifest"};
constexpr std::string_view known_answer_public_key_hex{

    "48683d91978e31eb3dddb8b0473482d2b88a5f625949fd8f58a561e696bd4c27d05b38dbb2"
    "edf01e664efd81be1ea893"
    "688ce68aa2d51c5958f8bbc6eb4e89ee67d2c0320954d57212cac7229ff1d6eaf03928bd51"
    "511f8d88d847736c7de273"
    "0d5978e5410713160978867711bf5539a0bfc4c350c2be572baf0ee2e2fb16ccfea08028d9"
    "9ac49aebb75937ddce111c"
    "dab62fff3cea8ba2233d1e56fbc5c5a1e726de63fadd2af016b119177fa3d971a2d9277173"
    "fce55b67745af0b7c21d59"
    "7dbeb93e6a32f341c49a5a8be9e825088d1f2aa45155d6c8ae15367e4eb003b8fdf7851071"
    "949739f9fff09023eaf451"
    "04d2a84a45906eed4671a44dc28d27987bb55df69e9e8561f61a80a72699503865fed9b7ee"
    "72a8e17a19c408144f4b29"
    "afef7031c3a6d8571610b42c9f421245a88f197e16812b031159b65b9687e5b3e934c5225a"
    "e98a79ba73d2b399d73510"
    "effad19e53b8450f0ba8fce1012fd98d260a74aaaa13fae249a006b1c34f5ba0b882f26378"
    "222fb36f2283c243f0ffeb"
    "5f1bb414a0a70d55e3d40a56b6cbc88ae1f03b7b2882d98deea28e145c9dedfd8eaf1cef2e"
    "d94a8b050f8964f46d1ea0"
    "d0c2a43e0dda6182adbf4f6ed175b6742257859bf22f3a417ecf1f9d89317b5e539d587af1"
    "6b9e1313e04514ffa64ba8"
    "b3ff2b8321f8811cb3fb022c8f644e70a4b80a2fbfee604abb7379091ea8e6c5c74dfc0283"
    "666b40c0793870028204a1"
    "36bf5da9568eb798d349038bdb0c11e03445e7847cb5069c75cf28ac601c7799d958210ddb"
    "cb226e51afef9f1de47b07"
    "3873d6d3f97456bede085082e74a298b2cd48f4b3093155f366c8fa601c6af858dfa32c084"
    "91b2a29887f90335949a5d"
    "6edaa679882a3a95d6bf6d970a221f4b9d3d8cbf384af81aac95e2b3294e04789ac83727a5"
    "dc04559f96af41d8a05351"
    "6feeeebc52746eb6ab2819e09108710d835f011fa63065872ad334d5cdffb2b2310507e92f"
    "c993ae317da97f4f309cda"
    "f0f67ed99d90215576083849f953b246d7fedb3fdb67679850a5ad404e64147fb7cf4f6aed"
    "dd05afb4b834968d1fe880"
    "14960dce5d942236526e12a478d69e5fbe6970310b308c06845018cfc7b2ab430a13a6b1ac"
    "7bb02cccbb3d911ac2f110"
    "68613fbe029bfdce02cf5cd38950ed72c83944edfbc75615af87f864c051f3c55456c54128"
    "63a40c06d1dab562bdff05"
    "71b8d3c3917bbd300880bba5e998239b95fa91b7d6416d4f398b3adbcd30983ed3592b4d9e"
    "f7d4236fd00f50d98aa53a"
    "235ac4172720f77d96172672980cfe8ff7a5a702783edc2ba31b2259015a112fc7f468a9c2"
    "f9464039002d30ef678b4c"
    "b798bc116216bf7a9a7c18ba03b7b58fd07515d3115049d3614be7a07e744300750df1d2c5"
    "8753389059eafc3d785ccd"
    "d31c07648bedc03a5c3b8ad46d064d59c13d57374729fc4e295362e2a5191204530428bc15"
    "22afa28ff5fe1655e304ca"
    "5bc8c27ad0e0c6a39dd4df28956c14b38cc93682cefe402bbd5e82d29c464e44eb5d37b48f"
    "c568dfe0cc6e8e16baea05"
    "e5135590f19294e73e8367b0216dbb815030b9de55913f08039c42351c59e5515dd5af8e08"
    "9a15e625e8f6dee639386c"
    "46497d7a263288774de581a7de9629b41b4424141f978fb8331208efdec3c6e0de39bc5706"
    "3f3dcd6c470373c08891ea"
    "29cbc7cc6d6483b8889083ace86aa7b51b1c2cfe6e2ad18d97ce36fbc56ea42fae97e6a7ac"
    "114864478c366df1ebb1e7"
    "b11a9098504fd5975bdf1f49dc70002b63c1739a9d263fbad4073f6a9f6c2b8af4b4c332a1"
    "03a0cffa5deeb2d062ca3c"
    "215fd360026be7c5164f4a4424ef74948804d66f46487732c8202c795478647b4ea71d627c"
    "086024cca354a41f0877b3"
    "8f19b3774ad2095c8da53b069e21c76ae2d2007e16719ed40080d334f7da52e9f5a5990439"
    "caf083a95b833f02ad10a0"
    "8c1a6d0f260c007285bd4a2f47703a5aef465287d253b18ac22514316210ff566814b10f87"
    "a293d6f199d3c3959990d0"
    "c1268b4f50d5f9fcefbbf237bd0c28b80182d6659741f14f10bfbb21bba12ab620aa2396f5"
    "6c0686b4ea901799022421"
    "6b2fe8ad76c4a9148eef9a86a3635a6aa77bc1dcfb6fba59a77dfda9b7530dc0ca8648c8d9"
    "73738e01bab8f08b4905e8"
    "4aa4641bd602410cd97520265f2f231f2b35e15eb2fa04d2bd94d5a77abaf1e0e161010a99"
    "0087f5b46ea988b2bc0512"
    "fda0fa923dadd6c45c5301d09483673265b5ab2e10f4ba520f6bbad564a5c3d5e27bdb080f"
    "7d20e13296a3181954c39c"
    "649c943ebe17df5c1f7aae0a8fe126c477585a5d4d648a0d008b6af5e8cd31be69a9296d4f"
    "3fd25ed86f221e4b93f65f"
    "5929967533624b9235750c30707550b58536d109a7131c5a5bbe4a5715567c12534aec7660"
    "761eebb9fae2891c774589"
    "b80e566ad557ddef7367196b7227ea9870ef09ddfec79d6b9319a6879b5205d76bf7aba5ac"
    "f33afb59d17fc54e68383d"
    "6be5a08e9b66da53dcde008bb294b8582bd132cdcc49959fdbc21e52721880c8ad0352c79f"
    "03a43bbd84c4cdfdc6c529"
    "005e1e7cd9a349a7168a35569ba5dea818968d5a91466bd6e64e20bf62417198afc4e81c28"
    "dd77ed4028232398b52fbd"
    "e86bc84f475b9016710ce2aabc11a06b4dbac901ec16cf365ca3f2d53813948a693a0f93e7"
    "9c46ca5d5a6dca3d28ca50"
    "ad18bd13fca55059dd9b185f79f9c47196a4e81b2104bc460a051e02f2e8444f"};
constexpr std::string_view known_answer_signature_hex{

    "ed644600e3b9620d22665c21fb8b333164261612903ff3882bea90d3b128a9d7546f45a4ab"
    "96cbb08b7451dbc42c341a"
    "390333e406ce5638ea5fc2fdd49e6530f89e23bdbf4b75dfe78c4cdf02f4844e875dc79daf"
    "a468896c419efa2f65663a"
    "c2ee47d4aef75847f18353ec9e0502d1b07a950572959befab3e1ebf04d4ffbf5a65884f87"
    "78df0955374285600e2bfa"
    "9b5fdf66f1c5158fb6abb0372a880ef8f8eb97e582fb7414fc7c504752107ae510bd16f252"
    "9b7de07453c5cd754f4329"
    "5e11ebfba632fff14b0df7d2a70ab02d2405ea77bfc4c2972d8f2a945aa480ba990f3502f1"
    "9344578fda3c728d2e7fa6"
    "35449429d01b74524405b61300fd72e3869e6a181900dadc2f90be121f4e79037584424081"
    "d3a46b3f0ca952f3fab5d7"
    "28a297cb0bc2d3c69e1e791b4dd9b0ca4c262666ce9736de0d035a97da5131c2c46bc72696"
    "2f1f778e68574fe343f7c9"
    "53d500abc3028a1fcafc90f2a03b0505e492092bb727006330ae68f4a2bb3bee74a80f068e"
    "368eb36635dbb49087d29d"
    "c2b2c3dc5b7b15564f16eb89bad401e876dfc81b4e7eeeb2bad6e2c588c7688d987c293fe8"
    "b133432bbd9c5c66462f4a"
    "0fccf4c3fceb7f5de6ca2d4fd33d1ae4bc5d280cf07b751aeaacf8d165cb4a1ca296a7ca65"
    "46eb5e7effb249b098bc73"
    "bb90c252a20992bc228239119fda0fc0bf779d71d8526adf79fe437fb3324da9b87462eed4"
    "82ccff175181b9662d40f2"
    "034dd466b6554290397f165c0582b78cad611979cc810de2e952a6745b8fd673e52357b245"
    "228a936d62451db5bfa17f"
    "701dcc8f4a8be84369ef848d4ef620eb9ad2630b1afc117a414def784fb58812c9ffac39ea"
    "6bc59acda9e170e6c950d4"
    "79b40276c0d3450b23e10b4ae879b95cf00e6ddadd0947acfc31e95549d475ca455bea4015"
    "45951a93f8749fecbd0592"
    "0e0507a41da105d650e3e03806962481ecf63366c5d00e4f8e0eb312cacc7c542fba9f63ef"
    "6caa7ecc273d03e34ecf13"
    "a7959a51a0b354eb98c141c6a1ca1e38fc199db3da3bce0b5de935518ee154a4ed0dcbef6c"
    "8317407e251b5e4c5d62dd"
    "3cd9dcb51b0326aff35dbe4c5f8a9fed371af90b95e9dde008d95f1864b0b96ff1c7ffc094"
    "d875a36e429728b9d2377b"
    "fa0f6151adb7f10651df69b75e8539798cc9f6feec371f13933d6ec68e07646f3d0c77c27f"
    "e1573b9944dfbf1a1a400b"
    "1773e8faefcac8406398fad44454f8a13b04710bbdfa046935be421ed6cbb26b2b6b3637d3"
    "9b0717cc5918b4a821fb9d"
    "320a9e4f9b5f23ac32f37c5e2ae5edb57984c530792e7357055527fd278b6130f774b0b3ce"
    "c147f2e64b273f1677ce7b"
    "24f3bd764fb957d416a5ccf5529ea0ab6ac6dd5f93ea5e5e56e27512c0a290519ad2307a6b"
    "041f97acde8417fc00bc10"
    "03897ba455011fbfc2eae8b1e23bab6b130d1e93834533fc0c5166f081706a7f667329ae13"
    "b6ddf830b465f33ff33be6"
    "7b86dec33192b73e5273b3d915f0f3a850e647a5ace1464910e6fc0f62dfb0e6a9069460e3"
    "2937a84123e13943913e56"
    "1423ede220a70bfb748c356de7870bfd3c9bea01120548c86988eb75ad1f23ee59d86d5e85"
    "7c0db3c92f7cc4c935c6f0"
    "712f0efe691d0cc1601a9af66cf0dc2bbd170b66be42e8d60f1b8c2c00d096a9076d8475de"
    "6f233b579c7e502e54daa0"
    "0953c053c76a03e220c149f6d1d0f46cdba3c83bdbae2aeb07071c34765ccc0f2fa231931f"
    "e2b02437ba803c8757cef6"
    "122f292d1a7df6baa963670434d73457c6adea8247f4d28932ef46d618f68ed195af111cf9"
    "d64d3dec68bb0bfe53a4ea"
    "ffac449ae9691f70c15da19108527ea2ecca141bae78d3de93ccc9713a6e94788cd1ec3a56"
    "2f74df0505e28274656f8e"
    "0d48641324e9162f67dabdacc6c99380d6bd92d9ea0740fbf2290b2be72592bc0da02a28e8"
    "c3a6bd313fd7c57ed9cd26"
    "b499af7a84b9046bd2c649527f64b34da864b83ef8aae92fa565dd18012b9e2561f7bd32c5"
    "cd7b55d69adc2a27774731"
    "eb579068d78addf4861bcb0b200ad9364ea6f8678c1bcaac4c0bba40c33289596761c3d04a"
    "2cca2a4bacbc1073d58357"
    "15e26a941f6b1f04a487c4f27c2e88214fecf1c353ef16b0849ea62f7a4b9523027355da53"
    "7b7ee00d6a5e9813cd733a"
    "1b424a4daefb27546b405361ac7bd206baefec56ec0c0229fcb5b4151b82d3c1da106911bb"
    "f01e91517ea1fce78330c0"
    "f60c3102618a210e12350c4315c995aa0016e38525fb892e410b81bfbd4af13a0b4d412baf"
    "8dea4ddc08d8a92ac80007"
    "0ac1ada91e74c39e613fb72247a0b88971161d8db3ac6343f3bee79f3fbe4b60f0dd57dffe"
    "4bc9074af2d8145518b4fc"
    "88239570babe4c73771ab9b71b68d4754ae173a12e75b372726945bd44fc06ce8ddbc3c62f"
    "6981e0d8f1409622978e19"
    "17587e0b767f7c5458bae5d408d1d4845e3f0b786d9a1897a588314704c3306d6dd2f2c4fa"
    "e99b82006104988bbcaf41"
    "ce807e554d5de4b46f8103a06d65e24c135f1a6301cda342a962031a5072bfd30b1fafb1dc"
    "a8946363c4e77ee9aecd55"
    "5355748219ad665b4a4a4bcff6507bea39ee62a5cbfd4385084ac2d2a42718879f8d4ef845"
    "4003f632ddf0f59289dfd0"
    "c27065c8d331f8e20c870c12c7d75658374fc5aa4949e1f04081d6f97c924bea3263ae14e0"
    "92db80c67972ca59ab132a"
    "2085f92845bc5d7628b9b76514c05e490c4e14a3260614cf37c6cb881a67cb10dfd904d01e"
    "0d7f7bd5a21271b8b99e1c"
    "586e75b7e263641846a11ff748f81dd81c167561242351c2363fcd20a7e572988a8f3d07ef"
    "ae90ab5f53b2685e3c797a"
    "f5c5f158f7adc3d27aa3b8e83507c7c2dab0e548c0e3321da38b1c636d99ff812390b94931"
    "ee27ba7736c1dc9bf38706"
    "e1b8c2124761b207a899d377eaabc9e5b8dd348d49237bad408af3ed143a1045b44dcfb777"
    "9052e53cbc0469f6a8477a"
    "42e4b92707aa4b8bdfad62cbf53d2e0221742800e6136245310a9d34688017c5ebe4369ecd"
    "2115dd46db931993f22363"
    "e3564cb6413cefa16a0d8741f05ad2cb24c7973bb0532af6f3a38edd2a3490c3c19f6704eb"
    "4d58496f5f6bfa9d16e4ed"
    "e5e1dd41f0fa64359a7c3c9b4eb3c73afd539be85a2a769cb1ccfe56436649e4e14f9eec4c"
    "0e69aed526c49b9b2d9411"
    "702cef8ee882923e2fc32c84577c565e4e3af8ac3f79f79819b401cfc19c226c6fbe9376ab"
    "a5f80d1250aa5425d0b420"
    "48d178e967ca56e112df2cb68c897515fb593ae444d3441a6b4cfa497f0d55a7ceea8719b1"
    "be82dbe2903fa62d603676"
    "2091d2592ec6525c5c39ab31261308de60ea55aad3438570514a38ba55d7d23b02f51ab0f9"
    "4de32a9912100f41b0d363"
    "8f05c9280de589effb5639aa8e4590fe451569a67490e93a08fe4487cf1ea0a8e2f478a34e"
    "094ee43c67d61a4759dab6"
    "f185c3898622ebf1c142c4ba2f4986f80e0a7b96ad4561416298f115f73bcf50b83e42cbf6"
    "ff2773fdf500f50689c7fc"
    "ddd2f8780d82544154be77fc692f8deb76464af84caf31a601bb7be635750c44637da26172"
    "bccb79da65437d5871737e"
    "d7031f7084308961bef836810c8e5bc4a5459edf8b6bba7e47d3d81f50973f517fa3878a84"
    "5956dec014e629746c1405"
    "92f25ad238fbfa12638d69553ad184c041e83adc23c72019c172e658aad9778cfb3d9ce900"
    "fc6af2e032b1ff1dbfcb0d"
    "658b07c4b9e6145f542d685e1485aa217a393985c74bb55f0ea217441a664feb774255b9d1"
    "7adff0c122c000aa4afb59"
    "d7b989f0eca0fd88cf1b5d3ebb697b71f38d1f71bf9e8f08fafbc5a5942af9150acfb4521b"
    "58dba8aa3735a90ebe9ac2"
    "437d9b8939259a000f64ead8ab9694edcd2746ac7c6275a525ec2fd6fcca12f808377f19fe"
    "6686af2f4f7a1204874b55"
    "d87be0255078b4aa00bc8101e63496f9788484dfdbb0ca36eb57f2c2970ea617cadbf10130"
    "f29c7da853b67ccacf82e2"
    "54ff865ecc0c966f3c9c9251e72f72479b42babbc4230fdb196a9102f7a9eebbfb2be33edf"
    "5460b62c6b467af0311e9d"
    "2390d22b2e4ba8e5ee0c5e8e29518f020e66a7e41d258dfc5eb37e55f3670de34d9b169945"
    "2bd4e88a69212330daf315"
    "6f6356e19ff70f50fc9be4d6843f489d0816cb34822da297475e2bb42d825c1947425f6195"
    "febe9833f44f62c2bb5f95"
    "ce755dfb5bc48848039624df6f3a777af52fdf8a1475e1d0da29d3ffa93fc8864ed6f75ebc"
    "a305a4f1d83a75ac0b715e"
    "7ebcef44852643c89e37d81c5bb7d84b0b00cd649f1cc5abc5c68422e4bf11b0d0b32d32c6"
    "1e84128f9bab7b1db948ec"
    "a5739ecafb889e95fd1df8a8d679863da773646b92aae09a19b276d62f4583480c6e94f316"
    "04e518a5c264964fb3dc22"
    "1d2c9184c9087dfc6a32cc0e9874bbe95ab9a06c896fa08e918ca76095a23cecdeb1b2b0ff"
    "06e00d9df02f7ed57b10ab"
    "6d425c609bb5ca320c36142baad0bcd4ea952dc03ea747478462cff4c7e2e249be90751fca"
    "51cc77852e9518710fa270"
    "cef5b1b7e313bcd1ed9e63bd4230847d7badecd4175d44f42e1d560f10c5be8e7da4bfdbfe"
    "6b71d3131a29404547b0b6"
    "597b9dd6d80c1220516b71829bd9e15d9398afd9e9fc000000000000000000000000000000"
    "0000050810151f26"};

static_assert(known_answer_public_key_hex.size() == 3904U);
static_assert(known_answer_signature_hex.size() == 6618U);

[[nodiscard]] auto bytes_of(std::string_view text) -> std::vector<std::byte> {
    const auto bytes{
        std::as_bytes(std::span<const char>{text.data(), text.size()})};
    return std::vector<std::byte>{bytes.begin(), bytes.end()};
}

[[nodiscard]] auto uppercase(std::string_view text) -> std::string {
    std::string upper{text};
    for (auto &character : upper) {
        if (character >= 'a' && character <= 'f') {
            character = static_cast<char>(character - 'a' + 'A');
        }
    }
    return upper;
}

template <typename T>
[[nodiscard]] auto error_code_of(const refrain::result<T> &value) -> int {
    return value.has_value() ? -1 : static_cast<int>(value.error().code);
}

[[nodiscard]] auto parse_error() -> int {
    return static_cast<int>(refrain::error_code::parse_error);
}

[[nodiscard]] auto invalid_argument() -> int {
    return static_cast<int>(refrain::error_code::invalid_argument);
}

[[nodiscard]] auto known_keypair() -> refrain::result<ml_dsa_65_keypair> {
    auto seed{parse_seed_hex(known_answer_seed_hex)};
    if (!seed) {
        return std::unexpected{seed.error()};
    }
    return keypair_from_seed(*seed);
}

const suite signature_tests = [] {
    "signature/initialize is idempotent and succeeds"_test = [] {
        expect(initialize().has_value());
        // A second call is a cached no-op over the loaded OpenSSL provider.
        expect(initialize().has_value());
    };

    "signature/ML-DSA-65 FIPS 204 known-answer vector"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair))
            << "known-answer seed derives a keypair";
        if (!pair) {
            return;
        }
        expect(pair->public_key.bytes.size() == 1952U);
        expect(pair->secret_key.bytes.size() == 4032U);
        expect(to_hex(pair->public_key) == known_answer_public_key_hex);
        expect(to_hex(pair->secret_key).size() == 8064U);

        const auto message{bytes_of(known_answer_message)};
        const auto signed_result{sign(message, pair->secret_key)};
        expect(signed_result.has_value()) << "known-answer message signs";
        if (!signed_result) {
            return;
        }
        expect((*signed_result).size() == 3309U);
        expect(to_hex(*signed_result) == known_answer_signature_hex);
        expect(verify(message, *signed_result, pair->public_key).has_value());

        const auto parsed_public{
            parse_public_key_hex(known_answer_public_key_hex)};
        const auto parsed_signature{
            parse_signature_hex(known_answer_signature_hex)};
        expect(parsed_public.has_value());
        expect(parsed_signature.has_value());
        if (parsed_public && parsed_signature) {
            expect(to_hex(*parsed_public) == known_answer_public_key_hex);
            expect(to_hex(*parsed_signature) == known_answer_signature_hex);
            expect(
                verify(message, *parsed_signature, *parsed_public).has_value());
        }

        const auto parsed_secret{
            parse_secret_key_hex(to_hex(pair->secret_key))};
        expect(parsed_secret.has_value());
        if (parsed_secret) {
            const auto resigned{sign(message, *parsed_secret)};
            expect(resigned.has_value());
            if (resigned) {
                expect(to_hex(*resigned) == known_answer_signature_hex);
                expect(
                    verify(message, *resigned, pair->public_key).has_value());
            }
        }
    };

    "signature/keypair_from_seed is deterministic for arbitrary seeds"_test =
        [] {
            const ml_dsa_65_seed zero_seed{};
            const auto first{keypair_from_seed(zero_seed)};
            const auto second{keypair_from_seed(zero_seed)};
            expect(first.has_value() && second.has_value());
            if (first && second) {
                expect(to_hex(first->public_key) == to_hex(second->public_key));
                expect(to_hex(first->secret_key) == to_hex(second->secret_key));
                expect(to_hex(first->public_key).size() == 3904U);
                expect(to_hex(first->secret_key).size() == 8064U);
            }

            ml_dsa_65_seed pattern{};
            for (std::size_t index{0}; index < pattern.size(); ++index) {
                pattern[index] = static_cast<std::byte>(index);
            }
            const auto patterned{keypair_from_seed(pattern)};
            expect(static_cast<bool>(patterned));
            if (first && patterned) {
                // A different seed must produce a different public key.
                expect(to_hex(first->public_key) !=
                       to_hex(patterned->public_key));
            }
        };

    "signature/sign is deterministic and message-sensitive"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair));
        if (!pair) {
            return;
        }
        const auto message{bytes_of("refrain:rfmod-manifest")};
        const auto first{sign(message, pair->secret_key)};
        const auto second{sign(message, pair->secret_key)};
        expect(first.has_value() && second.has_value());
        if (!first || !second) {
            return;
        }
        expect(to_hex(*first) == to_hex(*second));

        auto changed{message};
        changed.push_back(std::byte{0x00});
        const auto altered{sign(changed, pair->secret_key)};
        expect(altered.has_value());
        if (altered) {
            expect(to_hex(*altered) != to_hex(*first));
        }

        // The empty message is a valid message and signs/verifies cleanly.
        const auto empty{sign(std::span<const std::byte>{}, pair->secret_key)};
        expect(empty.has_value());
        if (empty) {
            expect(
                verify(std::span<const std::byte>{}, *empty, pair->public_key)
                    .has_value());
            expect(error_code_of(verify(message, *empty, pair->public_key)) ==
                   parse_error());
        }
    };

    "signature/verify rejects tampered signatures, wrong messages and wrong "
    "keys"_test = [] {
        const auto pair{known_keypair()};
        const auto parsed{parse_signature_hex(known_answer_signature_hex)};
        expect(pair.has_value() && parsed.has_value());
        if (!pair || !parsed) {
            return;
        }
        const auto message{bytes_of(known_answer_message)};
        expect(verify(message, *parsed, pair->public_key).has_value());

        // Flipping any signature byte invalidates the signature.
        for (const std::size_t index : {0U, 48U, 100U, 1654U, 3308U}) {
            auto tampered{*parsed};
            tampered[index] ^= std::byte{0x01};
            expect(error_code_of(verify(message, tampered, pair->public_key)) ==
                   parse_error())
                << "flipped signature byte " << index;
        }
        expect(verify(message, *parsed, pair->public_key).has_value());

        // Different messages are rejected.
        auto extended{message};
        extended.push_back(std::byte{0x00});
        expect(error_code_of(verify(extended, *parsed, pair->public_key)) ==
               parse_error());
        if (!message.empty()) {
            auto flipped{message};
            flipped[0] ^= std::byte{0x01};
            expect(error_code_of(verify(flipped, *parsed, pair->public_key)) ==
                   parse_error());
            expect(verify(message, *parsed, pair->public_key).has_value());
        }

        // A different key cannot verify this keypair's signature.
        const auto other_seed{parse_seed_hex(std::string(64, 'a'))};
        expect(other_seed.has_value());
        if (other_seed) {
            const auto other_pair{keypair_from_seed(*other_seed)};
            expect(other_pair.has_value());
            if (other_pair) {
                expect(error_code_of(
                           verify(message, *parsed, other_pair->public_key)) ==
                       parse_error());
            }
        }

        // All-zero keys and signatures parse but never verify.
        const auto zero_key{parse_public_key_hex(std::string(3904, '0'))};
        const auto zero_sig{parse_signature_hex(std::string(6618, '0'))};
        expect(zero_key.has_value() && zero_sig.has_value());
        if (zero_key && zero_sig) {
            expect(error_code_of(verify(message, *zero_sig, *zero_key)) ==
                   parse_error());
            expect(error_code_of(verify(message, *parsed, *zero_key)) ==
                   parse_error());
            expect(error_code_of(verify(message, *zero_sig,
                                        pair->public_key)) == parse_error());
        }
    };

    "signature/parse helpers reject malformed hex and wrong lengths"_test = [] {
        expect(error_code_of(parse_public_key_hex("")) == invalid_argument());
        expect(error_code_of(parse_public_key_hex(std::string(3903, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_public_key_hex(std::string(3905, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_public_key_hex(std::string(3904, 'g'))) ==
               invalid_argument());

        expect(error_code_of(parse_secret_key_hex("")) == invalid_argument());
        expect(error_code_of(parse_secret_key_hex(std::string(8063, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_secret_key_hex(std::string(8065, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_secret_key_hex(std::string(8064, 'z'))) ==
               invalid_argument());
        expect(error_code_of(parse_secret_key_hex(std::string(8064, 'a'))) ==
               invalid_argument());

        expect(error_code_of(parse_signature_hex("")) == invalid_argument());
        expect(error_code_of(parse_signature_hex(std::string(6617, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_signature_hex(std::string(6619, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_signature_hex(std::string(6618, ' '))) ==
               invalid_argument());

        expect(error_code_of(parse_seed_hex("")) == invalid_argument());
        expect(error_code_of(parse_seed_hex(std::string(63, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_seed_hex(std::string(65, 'a'))) ==
               invalid_argument());
        expect(error_code_of(parse_seed_hex(std::string(64, 'g'))) ==
               invalid_argument());
    };

    "signature/parse_secret_key_hex rejects corrupted key material"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair));
        if (!pair) {
            return;
        }
        const auto valid_hex{to_hex(pair->secret_key)};
        expect(parse_secret_key_hex(valid_hex).has_value());

        // Byte 64 is the first byte of the embedded `tr` hash; changing it
        // makes the key disagree with the public key derived from its own
        // secret polynomials.
        auto corrupt_tr{valid_hex};
        expect(corrupt_tr.size() > 129U);
        corrupt_tr[128] = corrupt_tr[128] == '0' ? '1' : '0';
        expect(error_code_of(parse_secret_key_hex(corrupt_tr)) ==
               invalid_argument());

        // Changing `rho` changes the derived public key and is likewise
        // rejected.
        auto corrupt_rho{valid_hex};
        corrupt_rho[0] = corrupt_rho[0] == '0' ? '1' : '0';
        expect(error_code_of(parse_secret_key_hex(corrupt_rho)) ==
               invalid_argument());

        // An all-zero expanded key is not a valid FIPS 204 keypair.
        expect(error_code_of(parse_secret_key_hex(std::string(8064, '0'))) ==
               invalid_argument());
    };

    "signature/to_hex round-trips keys and signatures (uppercase accepted)"_test =
        [] {
            const auto pair{known_keypair()};
            const auto parsed_public{
                parse_public_key_hex(known_answer_public_key_hex)};
            const auto parsed_signature{
                parse_signature_hex(known_answer_signature_hex)};
            expect(pair.has_value() && parsed_public.has_value() &&
                   parsed_signature.has_value());
            if (!pair || !parsed_public || !parsed_signature) {
                return;
            }
            expect(to_hex(*parsed_public) == known_answer_public_key_hex);
            expect(to_hex(*parsed_signature) == known_answer_signature_hex);
            expect(to_hex(pair->public_key) == known_answer_public_key_hex);

            const auto uppercase_public{
                parse_public_key_hex(uppercase(known_answer_public_key_hex))};
            const auto uppercase_signature{
                parse_signature_hex(uppercase(known_answer_signature_hex))};
            const auto uppercase_secret{
                parse_secret_key_hex(uppercase(to_hex(pair->secret_key)))};
            expect(uppercase_public.has_value() &&
                   uppercase_signature.has_value() &&
                   uppercase_secret.has_value());
            if (!uppercase_public || !uppercase_signature ||
                !uppercase_secret) {
                return;
            }
            expect(to_hex(*uppercase_public) == known_answer_public_key_hex);
            expect(to_hex(*uppercase_signature) == known_answer_signature_hex);
            expect(to_hex(*uppercase_secret) == to_hex(pair->secret_key));

            const auto message{bytes_of(known_answer_message)};
            const auto resigned{sign(message, *uppercase_secret)};
            expect(resigned.has_value());
            if (resigned) {
                expect(to_hex(*resigned) == known_answer_signature_hex);
            }
        };

    "signature/generated keypair signs and verifies arbitrary messages"_test =
        [] {
            ml_dsa_65_seed seed{};
            for (std::size_t index{0}; index < seed.size(); ++index) {
                seed[index] = static_cast<std::byte>(index + 1U);
            }
            const auto pair{keypair_from_seed(seed)};
            expect(static_cast<bool>(pair));
            if (!pair) {
                return;
            }
            const std::array<std::string_view, 3> messages{
                "refrain:rfmod-manifest", "", "x"};
            for (const auto text : messages) {
                const auto bytes{bytes_of(text)};
                const auto signed_result{sign(bytes, pair->secret_key)};
                expect(signed_result.has_value());
                if (!signed_result) {
                    continue;
                }
                expect(verify(bytes, *signed_result, pair->public_key)
                           .has_value());
                const auto repeated{sign(bytes, pair->secret_key)};
                expect(repeated.has_value());
                if (repeated) {
                    expect(to_hex(*signed_result) == to_hex(*repeated));
                }
            }

            // Another key cannot verify this keypair's signatures.
            const ml_dsa_65_seed other_seed{std::byte{0x01}};
            const auto other_pair{keypair_from_seed(other_seed)};
            expect(static_cast<bool>(other_pair));
            if (other_pair) {
                const auto bytes{bytes_of("cross-key")};
                const auto signed_result{sign(bytes, pair->secret_key)};
                expect(signed_result.has_value());
                if (signed_result) {
                    expect(error_code_of(verify(bytes, *signed_result,
                                                other_pair->public_key)) ==
                           parse_error());
                }
            }
        };

    "signature/1 MiB message signs deterministically and verifies"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair));
        if (!pair) {
            return;
        }
        std::vector<std::byte> message(1U << 20U);
        for (std::size_t index{0}; index < message.size(); ++index) {
            message[index] = static_cast<std::byte>(index % 251U);
        }
        const auto first{sign(message, pair->secret_key)};
        const auto second{sign(message, pair->secret_key)};
        expect(first.has_value() && second.has_value());
        if (!first || !second) {
            return;
        }
        expect(to_hex(*first) == to_hex(*second));
        expect(verify(message, *first, pair->public_key).has_value());

        const auto middle{message.size() / 2U};
        message[middle] ^= std::byte{0x01};
        expect(error_code_of(verify(message, *first, pair->public_key)) ==
               parse_error());
        message[middle] ^= std::byte{0x01};
        expect(verify(message, *first, pair->public_key).has_value());
    };

    "signature/secret key copies and moves stay independent"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair));
        if (!pair) {
            return;
        }
        const auto message{bytes_of(known_answer_message)};
        const auto expected{sign(message, pair->secret_key)};
        expect(expected.has_value());
        if (!expected) {
            return;
        }
        {
            // A copy owns its own bytes and signs identically; destroying it
            // (which zeroizes its storage) must not affect the original.
            auto copy{pair->secret_key};
            expect(to_hex(copy) == to_hex(pair->secret_key));
            const auto signed_copy{sign(message, copy)};
            expect(signed_copy.has_value() &&
                   to_hex(*signed_copy) == to_hex(*expected));
        }
        const auto original{sign(message, pair->secret_key)};
        expect(original.has_value() && to_hex(*original) == to_hex(*expected));

        auto copied_pair{*pair};
        const auto signed_copy{sign(message, copied_pair.secret_key)};
        expect(signed_copy.has_value() &&
               to_hex(*signed_copy) == to_hex(*expected));
        auto moved_pair{std::move(copied_pair)};
        const auto signed_move{sign(message, moved_pair.secret_key)};
        expect(signed_move.has_value() &&
               to_hex(*signed_move) == to_hex(*expected));
        expect(to_hex(moved_pair.public_key) == to_hex(pair->public_key));
        // The original keypair is still usable after copies were destroyed.
        const auto still_usable{sign(message, pair->secret_key)};
        expect(still_usable.has_value() &&
               to_hex(*still_usable) == to_hex(*expected));
        expect(verify(message, *still_usable, pair->public_key).has_value());
    };

    "signature/secret key zeroizes its storage on destruction"_test = [] {
        const auto pair{known_keypair()};
        expect(static_cast<bool>(pair));
        if (!pair) {
            return;
        }
        alignas(ml_dsa_65_secret_key)
            std::array<std::byte, sizeof(ml_dsa_65_secret_key)>
                storage{};
        auto *placed =
            new (storage.data()) ml_dsa_65_secret_key(pair->secret_key);
        expect(
            !std::all_of(storage.begin(), storage.end(), [](std::byte value) {
                return value == std::byte{0};
            }));
        const auto message{bytes_of(known_answer_message)};
        const auto signed_result{sign(message, *placed)};
        expect(signed_result.has_value() &&
               to_hex(*signed_result) == known_answer_signature_hex);
        placed->~ml_dsa_65_secret_key();
        expect(std::all_of(storage.begin(), storage.end(), [](std::byte value) {
            return value == std::byte{0};
        }));
    };

    "signature/sign rejects an invalid secret key"_test = [] {
        const auto message{bytes_of("invalid-key")};
        const ml_dsa_65_secret_key zero_secret{};
        const auto signed_result{sign(message, zero_secret)};
        expect(!signed_result);
        if (!signed_result) {
            expect(static_cast<int>(signed_result.error().code) ==
                   invalid_argument());
        }
    };
};

} // namespace
